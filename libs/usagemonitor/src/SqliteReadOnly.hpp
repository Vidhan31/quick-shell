#pragma once

#include <QAtomicInteger>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>

namespace qs::plugins {

// Header-only RAII wrapper so qs_usagemonitor stays free of a Qt6::Sql link
// dependency while SQLite-backed plugins share safe read-only connection cleanup.
class ScopedReadOnlySqliteDb {
public:
    ScopedReadOnlySqliteDb(const QString &prefix,
                           const QString &path,
                           qint64 mmapSizeBytes,
                           int cacheSizeKb = 0)
        : m_connectionName(QStringLiteral("%1-%2").arg(prefix).arg(nextId())) {
        m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
        m_db.setDatabaseName(path);
        // QSQLITE_OPEN_READONLY is a flag (not key=value) documented in Qt SQL:
        // https://doc.qt.io/qt-6/sql-driver.html#qsqlite
        m_db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250"));
        if (!m_db.open()) {
            m_error = m_db.lastError().text();
            return;
        }
        QSqlQuery pragma(m_db);
        if (mmapSizeBytes > 0) {
            pragma.exec(QStringLiteral("PRAGMA mmap_size = %1").arg(mmapSizeBytes));
        }
        pragma.exec(QStringLiteral("PRAGMA temp_store = MEMORY"));
        if (cacheSizeKb != 0) {
            pragma.exec(QStringLiteral("PRAGMA cache_size = %1").arg(cacheSizeKb));
        }
        m_open = true;
    }

    ~ScopedReadOnlySqliteDb() {
        if (m_db.isOpen()) {
            m_db.close();
        }
        // Reset the handle before removeDatabase: Qt warns and leaves the
        // connection disabled while any handle still references it.
        m_db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }

    ScopedReadOnlySqliteDb(const ScopedReadOnlySqliteDb &) = delete;
    ScopedReadOnlySqliteDb &operator=(const ScopedReadOnlySqliteDb &) = delete;

    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] QSqlDatabase &db() { return m_db; }
    [[nodiscard]] const QString &error() const { return m_error; }

private:
    static int nextId() {
        static QAtomicInteger<int> counter = 0;
        return counter.fetchAndAddOrdered(1);
    }

    QString m_connectionName;
    QSqlDatabase m_db;
    QString m_error;
    bool m_open = false;
};

} // namespace qs::plugins
