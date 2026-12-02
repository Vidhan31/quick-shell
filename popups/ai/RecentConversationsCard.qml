pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../../theme"
import "../../components"

Rectangle {
  id: root

  // [{id, title, workspace, source, subSource, model, timestampMs, tokens, input, output, cacheRead, cacheWrite, reasoning, cost}, ...]
  property var conversations: []
  property int topLimit: 5
  property bool showAll: false
  property string expandedId: ""

  property var compactFn: function(v) {
    if (v >= 1e9) return (v / 1e9).toFixed(1) + "B";
    if (v >= 1e6) return (v / 1e6).toFixed(1) + "M";
    if (v >= 1e3) return (v / 1e3).toFixed(1) + "k";
    return Math.round(v).toString();
  }
  property var moneyFn: function(v) {
    return "$" + (v || 0).toFixed(2);
  }

  function findHost(): var {
    let p = root.parent;
    while (p) {
      if (typeof p.showTip === "function") return p;
      if (p.barWindow && typeof p.barWindow.showTip === "function") return p.barWindow;
      p = p.parent;
    }
    return null;
  }

  function hideTip(): void {
    const host = root.findHost();
    if (host && typeof host.hideTip === "function") {
      host.hideTip();
    }
  }

  Component.onDestruction: root.hideTip()

  function cleanTitle(rawTitle: string, workspace: string): string {
    let t = (rawTitle || "").trim();
    if (workspace && t.startsWith(workspace + ": ")) {
      t = t.slice(workspace.length + 2).trim();
    }
    t = t.replace(/@\[([^\]]+)\]/g, "$1");
    return t.length > 0 ? t : (workspace || "(untitled)");
  }

  function formatRelativeTime(tsMs: double): string {
    if (!tsMs || tsMs <= 0) return "";
    const diffSec = Math.max(0, Math.floor((Date.now() - tsMs) / 1000));
    if (diffSec < 60) return "now";
    if (diffSec < 3600) return Math.floor(diffSec / 60) + "m";
    if (diffSec < 86400) return Math.floor(diffSec / 3600) + "h";
    if (diffSec < 7 * 86400) return Math.floor(diffSec / 86400) + "d";
    return Qt.formatDate(new Date(tsMs), "d MMM");
  }

  function formatExactTime(tsMs: double): string {
    if (!tsMs || tsMs <= 0) return "";
    return Qt.formatDateTime(new Date(tsMs), "d MMM, HH:mm");
  }

  function sourceLabel(item: var): string {
    if (!item) return "";
    if (item.source === "oc") return "OpenCode";
    if (item.subSource === "cli") return "Antigravity CLI";
    if (item.subSource === "t3-acp") return "Antigravity ACP";
    return "Antigravity";
  }

  implicitWidth: 400
  implicitHeight: mainCol.implicitHeight + 20
  radius: Theme.radiusSection
  color: Theme.surface
  border.color: Theme.cardBorder
  border.width: 1

  readonly property int totalCount: root.conversations ? root.conversations.length : 0
  readonly property bool hasExcess: root.totalCount > root.topLimit

  readonly property var displayItems: {
    if (!root.conversations || root.conversations.length === 0) return [];
    const limit = (root.showAll || !root.hasExcess) ? root.totalCount : root.topLimit;
    return root.conversations.slice(0, limit);
  }

  Column {
    id: mainCol
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.margins: 10
    spacing: 6

    RowLayout {
      visible: root.displayItems.length > 0
      width: parent.width
      height: 18
      spacing: 6

      Item { Layout.preferredWidth: 12 }

      Text {
        Layout.preferredWidth: 44
        text: "Age"
        font.pixelSize: 10
        font.family: Theme.mono
        color: Theme.ink3
      }

      Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        horizontalAlignment: Text.AlignRight
        text: "In"
        font.pixelSize: 10
        font.family: Theme.mono
        color: Theme.ink3
      }

      Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        horizontalAlignment: Text.AlignRight
        text: "Out"
        font.pixelSize: 10
        font.family: Theme.mono
        color: Theme.ink3
      }

      Text {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        horizontalAlignment: Text.AlignRight
        text: "Cache"
        font.pixelSize: 10
        font.family: Theme.mono
        color: Theme.ink3
      }

      Text {
        Layout.preferredWidth: 62
        horizontalAlignment: Text.AlignRight
        text: "Total"
        font.pixelSize: 10
        font.family: Theme.mono
        color: Theme.ink3
      }

      Item { Layout.preferredWidth: 4 }
    }

    Hairline {
      visible: root.displayItems.length > 0
      width: parent.width
      color: Theme.lineMuted
    }

    Item {
      visible: root.displayItems.length === 0
      width: parent.width
      height: 48

      Text {
        anchors.centerIn: parent
        text: "No recent conversations found"
        font.pixelSize: 11
        font.family: Theme.mono
        color: Theme.ink3
      }
    }

    Column {
      visible: root.displayItems.length > 0
      width: parent.width
      spacing: 0

      Repeater {
        model: root.displayItems

        Column {
          id: rowWrap
          required property var modelData
          required property int index
          width: parent.width

          Rectangle {
            id: rowBox
            width: parent.width
            implicitHeight: rowCol.implicitHeight + 10
            radius: Theme.radiusBase
            color: rowBox.isExpanded ? Theme.selected : (rowMouse.containsMouse || rowBox.activeFocus ? Theme.hoverFill : "transparent")
            border.width: rowBox.activeFocus ? Theme.focusRingWidth : 0
            border.color: Theme.focusRing
            activeFocusOnTab: true

            readonly property string rowKey: (rowWrap.modelData.source || "") + ":" + (rowWrap.modelData.id || rowWrap.index)
            readonly property bool isExpanded: root.expandedId === rowBox.rowKey
            readonly property string displayTitle: root.cleanTitle(rowWrap.modelData.title || "", rowWrap.modelData.workspace || "")
            readonly property string tooltipMeta: {
              const parts = [];
              if (rowWrap.modelData.workspace) parts.push(rowWrap.modelData.workspace);
              parts.push(root.sourceLabel(rowWrap.modelData));
              const ts = root.formatExactTime(rowWrap.modelData.timestampMs || 0);
              if (ts) parts.push(ts);
              return parts.join(" · ");
            }

            Accessible.role: Accessible.Button
            Accessible.name: rowBox.displayTitle + ", " + root.compactFn(rowWrap.modelData.tokens || 0)

            Behavior on color { ColorAnimation { duration: Theme.durationFast } }
            Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

            function updateTip(): void {
              const host = root.findHost();
              if (!host) return;
              if (rowMouse.containsMouse || rowBox.activeFocus) {
                host.showTip(rowBox, rowBox.displayTitle, rowBox.tooltipMeta);
              } else {
                host.hideTip();
              }
            }

            onActiveFocusChanged: rowBox.updateTip()

            function activate(): void {
              root.expandedId = (root.expandedId === rowBox.rowKey ? "" : rowBox.rowKey);
            }

            Keys.onReturnPressed: event => {
              rowBox.activate();
              event.accepted = true;
            }
            Keys.onSpacePressed: event => {
              rowBox.activate();
              event.accepted = true;
            }

            MouseArea {
              id: rowMouse
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onEntered: rowBox.updateTip()
              onExited: rowBox.updateTip()
              onClicked: rowBox.activate()
            }

            Column {
              id: rowCol
              anchors.left: parent.left
              anchors.right: parent.right
              anchors.top: parent.top
              anchors.topMargin: 5
              anchors.leftMargin: 6
              anchors.rightMargin: 6
              spacing: 6

              RowLayout {
                width: parent.width
                height: 20
                spacing: 6

                Rectangle {
                  Layout.preferredWidth: 6
                  Layout.preferredHeight: 6
                  Layout.alignment: Qt.AlignVCenter
                  radius: 0
                  color: rowWrap.modelData.source === "oc" ? Theme.teal : Theme.violet
                }

                Text {
                  Layout.preferredWidth: 44
                  Layout.alignment: Qt.AlignVCenter
                  text: root.formatRelativeTime(rowWrap.modelData.timestampMs || 0)
                  font.pixelSize: 11
                  font.family: Theme.mono
                  color: Theme.ink3
                }

                Text {
                  Layout.fillWidth: true
                  Layout.preferredWidth: 1
                  Layout.alignment: Qt.AlignVCenter
                  horizontalAlignment: Text.AlignRight
                  text: root.compactFn(rowWrap.modelData.input || 0)
                  font.pixelSize: 11
                  font.family: Theme.mono
                  color: Theme.ink2
                }

                Text {
                  Layout.fillWidth: true
                  Layout.preferredWidth: 1
                  Layout.alignment: Qt.AlignVCenter
                  horizontalAlignment: Text.AlignRight
                  text: root.compactFn(rowWrap.modelData.output || 0)
                  font.pixelSize: 11
                  font.family: Theme.mono
                  color: Theme.ink2
                }

                Text {
                  Layout.fillWidth: true
                  Layout.preferredWidth: 1
                  Layout.alignment: Qt.AlignVCenter
                  horizontalAlignment: Text.AlignRight
                  text: root.compactFn(rowWrap.modelData.cacheRead || 0)
                  font.pixelSize: 11
                  font.family: Theme.mono
                  color: Theme.ink2
                }

                Text {
                  Layout.preferredWidth: 62
                  Layout.alignment: Qt.AlignVCenter
                  horizontalAlignment: Text.AlignRight
                  text: root.compactFn(rowWrap.modelData.tokens || 0)
                  font.pixelSize: 11
                  font.weight: Font.DemiBold
                  font.family: Theme.mono
                  color: Theme.ink1
                }
              }

              Column {
                id: detailDrawer
                visible: rowBox.isExpanded
                width: parent.width
                spacing: 4
                topPadding: 2
                bottomPadding: 2

                Hairline {
                  width: parent.width
                  color: Theme.cardBorder
                }

                Text {
                  width: parent.width
                  text: rowBox.displayTitle
                  font.pixelSize: 10
                  font.family: Theme.mono
                  color: Theme.ink1
                  wrapMode: Text.Wrap
                }

                GridLayout {
                  width: parent.width
                  columns: 2
                  rowSpacing: 4
                  columnSpacing: 10

                  Row {
                    spacing: 4
                    Text { text: "Source:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text {
                      text: root.sourceLabel(rowWrap.modelData)
                      font.pixelSize: 10
                      font.family: Theme.mono
                      color: rowWrap.modelData.source === "oc" ? Theme.teal : Theme.violet
                    }
                  }

                  Row {
                    visible: (rowWrap.modelData.workspace || "") !== ""
                    spacing: 4
                    Text { text: "Project:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text { text: rowWrap.modelData.workspace || ""; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink2 }
                  }

                  Row {
                    visible: (rowWrap.modelData.cost || 0) > 0
                    spacing: 4
                    Text { text: "Cost:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text { text: root.moneyFn(rowWrap.modelData.cost || 0); font.pixelSize: 10; font.family: Theme.mono; color: Theme.green }
                  }

                  Row {
                    visible: (rowWrap.modelData.reasoning || 0) > 0
                    spacing: 4
                    Text { text: "Reasoning:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text { text: root.compactFn(rowWrap.modelData.reasoning || 0); font.pixelSize: 10; font.family: Theme.mono; color: Theme.amber }
                  }

                  Row {
                    visible: (rowWrap.modelData.cacheWrite || 0) > 0
                    spacing: 4
                    Text { text: "Cache write:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text { text: root.compactFn(rowWrap.modelData.cacheWrite || 0); font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink2 }
                  }

                  Row {
                    visible: (rowWrap.modelData.model || "") !== ""
                    Layout.columnSpan: 2
                    spacing: 4
                    Text { text: "Model:"; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink3 }
                    Text { text: rowWrap.modelData.model || ""; font.pixelSize: 10; font.family: Theme.mono; color: Theme.ink2 }
                  }
                }
              }
            }
          }

          Hairline {
            visible: rowWrap.index < root.displayItems.length - 1
            width: parent.width
            color: Theme.lineMuted
          }
        }
      }
    }

    Item {
      visible: root.hasExcess
      width: parent.width
      height: 20

      Rectangle {
        id: footerPill
        anchors.centerIn: parent
        width: footerText.implicitWidth + 16
        height: 18
        radius: 0
        color: (footerMouse.containsMouse || footerPill.activeFocus) ? Theme.hoverWash : "transparent"
        border.width: footerPill.activeFocus ? Theme.focusRingWidth : 0
        border.color: Theme.focusRing
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: root.showAll ? ("Show top " + root.topLimit) : ("Show all " + root.totalCount + " conversations")

        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
        Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

        Keys.onReturnPressed: event => {
          root.showAll = !root.showAll;
          event.accepted = true;
        }
        Keys.onSpacePressed: event => {
          root.showAll = !root.showAll;
          event.accepted = true;
        }

        Text {
          id: footerText
          anchors.centerIn: parent
          text: root.showAll ? ("Show top " + root.topLimit + " ▴") : ("Show all " + root.totalCount + " conversations ▾")
          font.pixelSize: 10
          font.family: Theme.mono
          color: (footerMouse.containsMouse || footerPill.activeFocus) ? Theme.ink1 : Theme.ink3
        }

        MouseArea {
          id: footerMouse
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: root.showAll = !root.showAll
        }
      }
    }
  }
}
