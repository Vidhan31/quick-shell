pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../../theme"
import "../../components"

SectionCard {
  id: root

  property var sources: []
  property color barColor: Theme.violet

  readonly property double maxTokens: (root.sources.length > 0 && root.sources[0].raw > 0) ? root.sources[0].raw : 1

  height: sourcesCol.height + 8

  Column {
    id: sourcesCol
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.topMargin: 4
    anchors.leftMargin: 12
    anchors.rightMargin: 12

    Repeater {
      model: root.sources

      Column {
        id: sourceRow
        required property var modelData
        required property int index
        width: sourcesCol.width

        Hairline {
          visible: sourceRow.index > 0
          width: parent.width
          anchors.horizontalCenter: parent.horizontalCenter
        }

        RowLayout {
          width: parent.width
          height: 46

          Column {
            Layout.fillWidth: true
            spacing: 3

            Text {
              width: parent.width
              text: sourceRow.modelData.name
              font.pixelSize: Theme.fontBase
              font.family: Theme.mono
              color: Theme.ink2
              elide: Text.ElideMiddle
            }

            Rectangle {
              width: parent.width
              height: 3
              radius: 0
              color: Theme.cardBorder

              Rectangle {
                height: parent.height
                radius: parent.radius
                width: Math.max(3, Math.round(parent.width * Math.min(1.0, (sourceRow.modelData.raw !== undefined ? sourceRow.modelData.raw : 1) / root.maxTokens)))
                color: root.barColor
              }
            }
          }

          ColumnLayout {
            spacing: 2

            Text {
              Layout.alignment: Qt.AlignRight
              text: sourceRow.modelData.tokens
              font.pixelSize: Theme.fontMd
              font.family: Theme.mono
              color: Theme.ink1
            }
          }
        }
      }
    }
  }
}
