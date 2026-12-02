pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../../theme"
import "../../components"

Item {
  id: root

  property bool active: false
  property int selectedMonths: 1
  property double totalHypo: 0
  property double totalSavings: 0
  property var providerSummaries: []
  property string pricingStatus: ""
  property bool pricingReady: false
  property var costRows: []

  property var compactFn: function(v) { return String(v); }
  property var moneyFn: function(v) { return "$" + (v || 0).toFixed(2); }
  property var logoFn: function(p) { return ""; }

  opacity: root.active ? 1 : 0
  Behavior on opacity { OpacityAnimator { duration: 110 } }

  Flickable {
    anchors.fill: parent
    contentWidth: width
    contentHeight: costCol.height
    clip: true

    Column {
      id: costCol
      width: parent.width
      spacing: 9

      SectionHeader {
        width: parent.width
        label: "Estimated cost"
      }

      Rectangle {
        width: parent.width
        height: costSummaryCol.implicitHeight + 18
        color: Theme.surface
        border.color: Theme.cardBorder
        border.width: 1

        Column {
          id: costSummaryCol
          anchors.left: parent.left
          anchors.right: parent.right
          anchors.top: parent.top
          anchors.topMargin: 8
          anchors.leftMargin: 12
          anchors.rightMargin: 12
          spacing: 3

          RowLayout {
            width: parent.width
            height: 34

            Text {
              Layout.fillWidth: true
              text: "Combined estimate"
              font.pixelSize: Theme.fontMd
              font.weight: Font.DemiBold
              font.family: Theme.displayFont
              color: Theme.ink1
            }

            Text {
              text: root.moneyFn(root.totalHypo)
              font.pixelSize: 20
              font.weight: Font.DemiBold
              font.family: Theme.mono
              color: Theme.green
            }
          }

          Hairline {
            width: parent.width
          }

          Repeater {
            model: root.providerSummaries

            RowLayout {
              id: provRow
              required property var modelData
              width: costSummaryCol.width
              height: 21

              Text {
                Layout.fillWidth: true
                text: provRow.modelData.label
                font.pixelSize: Theme.fontBase
                font.family: Theme.textFont
                color: Theme.ink2
              }

              Text {
                text: root.moneyFn(provRow.modelData.cost)
                font.pixelSize: Theme.fontMd
                font.weight: Font.DemiBold
                font.family: Theme.mono
                color: Theme.green
              }
            }
          }

          Hairline {
            visible: root.totalSavings > 0
            width: parent.width
          }

          RowLayout {
            visible: root.totalSavings > 0
            width: parent.width
            height: 21

            Row {
              spacing: 6
              Layout.fillWidth: true

              Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Cache savings"
                font.pixelSize: Theme.fontBase
                font.family: Theme.textFont
                color: Theme.ink2
              }

              Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                height: 16
                width: savingsBadgeText.implicitWidth + 8
                radius: 0
                color: Theme.accentBg

                Text {
                  id: savingsBadgeText
                  anchors.centerIn: parent
                  text: "prompt cache"
                  font.pixelSize: 9
                  font.family: Theme.mono
                  color: Theme.accent
                }
              }
            }

            Text {
              text: "-" + root.moneyFn(root.totalSavings)
              font.pixelSize: Theme.fontMd
              font.weight: Font.DemiBold
              font.family: Theme.mono
              color: Theme.teal
            }
          }

          Text {
            width: parent.width
            text: root.pricingStatus
            font.pixelSize: Theme.fontSm
            font.family: Theme.textFont
            color: Theme.ink3
            wrapMode: Text.Wrap
          }
        }
      }

      SectionHeader {
        width: parent.width
        visible: root.costRows.length > 0
        label: "Models by cost"
      }

      CostModelsChart {
        width: parent.width
        visible: root.costRows.length > 0
        title: "Official API rates"
        selectedMonths: root.selectedMonths
        models: root.costRows
        showTotal: false
        emptyText: !root.pricingReady ? "Loading official pricing…" : "No model activity recorded in this period"
        compactFn: root.compactFn
        moneyFn: root.moneyFn
        logoFn: root.logoFn
      }

      Text {
        width: parent.width
        text: "What this usage would cost at official provider rates (Gemini → Google, Claude → Anthropic, Muse → Meta). Free-tier variants map to their paid counterpart; models without an official entry show unpriced. Cache savings show cost avoided by prompt caching."
        font.pixelSize: Theme.fontSm
        font.family: Theme.textFont
        color: Theme.ink3
        wrapMode: Text.Wrap
      }
    }
  }
}
