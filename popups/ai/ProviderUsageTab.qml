pragma ComponentBehavior: Bound
import QtQuick
import "../../theme"
import "../../components"

Item {
  id: root

  property bool active: false
  property string mode: "opencode"
  property string donutTitle: "Breakdown"
  property string modelsTitle: "Models"
  property bool showCacheWrite: true
  property bool includeMoney: true

  property var periods: []
  property int selectedMonths: 1
  property int selectedPeriod: 2
  signal periodSelected(int index)

  property var chartData: ({ input: 0, output: 0, cacheRead: 0, cacheWrite: 0, reasoning: 0, totalText: "--", totalSub: "tokens" })
  property var dailyUsage: []
  property var modelRows: []
  property var sourceRows: []
  property string updatedText: "never"
  property string errorText: ""

  property var compactFn: function(v) { return String(v); }
  property var moneyFn: function(v) { return "$" + (v || 0).toFixed(2); }

  opacity: root.active ? 1 : 0
  Behavior on opacity { OpacityAnimator { duration: 110 } }

  Flickable {
    anchors.fill: parent
    contentWidth: width
    contentHeight: providerCol.height
    clip: true

    Column {
      id: providerCol
      width: parent.width
      spacing: 12

      SectionHeader {
        width: parent.width
        label: "Token composition"
      }

      TokenDonutCard {
        width: parent.width
        title: root.donutTitle
        periods: root.periods
        selectedPeriod: root.selectedPeriod
        onPeriodSelected: idx => root.periodSelected(idx)

        inputTokens: root.chartData.input
        outputTokens: root.chartData.output
        cacheReadTokens: root.chartData.cacheRead
        cacheWriteTokens: root.chartData.cacheWrite
        reasoningTokens: root.chartData.reasoning
        showCacheWrite: root.showCacheWrite

        totalFormatted: root.chartData.totalText
        totalSubtitle: root.chartData.totalSub
        compactFn: root.compactFn
      }

      SectionHeader {
        width: parent.width
        label: "Usage timeline"
      }

      TokenTimelineChart {
        width: parent.width
        mode: root.mode
        primaryDaily: root.dailyUsage
        compactFn: root.compactFn
        moneyFn: root.includeMoney ? root.moneyFn : (function(v) { return "$" + (v || 0).toFixed(2); })
      }

      SectionHeader {
        width: parent.width
        visible: root.sourceRows.length > 0
        label: "Sources"
      }

      ProviderSourcesCard {
        width: parent.width
        visible: root.sourceRows.length > 0
        sources: root.sourceRows
      }

      SectionHeader {
        width: parent.width
        visible: root.modelRows.length > 0
        label: "Top models"
      }

      TopModelsChart {
        width: parent.width
        visible: root.modelRows.length > 0
        title: root.modelsTitle
        mode: root.mode
        models: root.modelRows
        selectedMonths: root.selectedMonths
        compactFn: root.compactFn
        moneyFn: root.includeMoney ? root.moneyFn : (function(v) { return "$" + (v || 0).toFixed(2); })
      }

      Text {
        width: parent.width
        text: "Updated " + root.updatedText
        font.pixelSize: Theme.fontSm
        font.family: Theme.mono
        color: Theme.ink3
      }

      Text {
        width: parent.width
        visible: root.errorText !== ""
        text: root.errorText
        font.pixelSize: Theme.fontSm
        font.family: Theme.mono
        color: Theme.red
        wrapMode: Text.Wrap
      }
    }
  }
}
