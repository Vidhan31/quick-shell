pragma ComponentBehavior: Bound
import QtQuick
import "../../theme"
import "../../components"

Flickable {
  id: root

  property var periods: []
  property int selectedMonths: 1
  property int selectedPeriod: 2
  signal periodSelected(int index)

  property var chartData: ({ input: 0, output: 0, cacheRead: 0, cacheWrite: 0, reasoning: 0, totalText: "--", totalSub: "tokens", ocTokens: 0, agyTokens: 0 })
  property var recentConversations: []
  property var primaryDaily: []
  property var secondaryDaily: []
  property var combinedModels: []
  property string statusSummary: ""
  property var errorEntries: []

  property var compactFn: function(v) { return String(v); }
  property var moneyFn: function(v) { return "$" + (v || 0).toFixed(2); }

  contentWidth: width
  contentHeight: overviewCol.height
  clip: true
  interactive: contentHeight > height

  Column {
    id: overviewCol
    width: parent.width
    spacing: 10

    SectionHeader {
      width: parent.width
      label: "Token distribution"
    }

    TokenDonutCard {
      width: parent.width
      title: "Composition"
      periods: root.periods
      selectedPeriod: root.selectedPeriod
      onPeriodSelected: idx => root.periodSelected(idx)

      inputTokens: root.chartData.input
      outputTokens: root.chartData.output
      cacheReadTokens: root.chartData.cacheRead
      cacheWriteTokens: root.chartData.cacheWrite
      reasoningTokens: root.chartData.reasoning
      showCacheWrite: true

      totalFormatted: root.chartData.totalText
      totalSubtitle: root.chartData.totalSub

      showProviderBar: true
      ocTokens: root.chartData.ocTokens
      agyTokens: root.chartData.agyTokens
      compactFn: root.compactFn
    }

    SectionHeader {
      width: parent.width
      visible: root.recentConversations.length > 0
      label: "Recent conversations"
    }

    RecentConversationsCard {
      width: parent.width
      visible: root.recentConversations.length > 0
      conversations: root.recentConversations
      compactFn: root.compactFn
      moneyFn: root.moneyFn
    }

    SectionHeader {
      width: parent.width
      label: "Usage timeline"
    }

    TokenTimelineChart {
      width: parent.width
      mode: "overview"
      primaryDaily: root.primaryDaily
      secondaryDaily: root.secondaryDaily
      compactFn: root.compactFn
      moneyFn: root.moneyFn
    }

    SectionHeader {
      width: overviewCol.width
      visible: root.combinedModels.length > 0
      label: "Top models"
    }

    TopModelsChart {
      width: overviewCol.width
      visible: root.combinedModels.length > 0
      title: "Combined models"
      mode: "overview"
      models: root.combinedModels
      selectedMonths: root.selectedMonths
      compactFn: root.compactFn
      moneyFn: root.moneyFn
    }

    Text {
      width: overviewCol.width
      text: root.statusSummary
      font.pixelSize: Theme.fontSm
      font.family: Theme.mono
      color: Theme.ink3
      wrapMode: Text.Wrap
    }

    Repeater {
      model: root.errorEntries

      Text {
        id: errText
        required property var modelData
        width: overviewCol.width
        visible: errText.modelData.error !== ""
        text: errText.modelData.label + ": " + errText.modelData.error
        font.pixelSize: Theme.fontSm
        font.family: Theme.mono
        color: Theme.red
        wrapMode: Text.Wrap
      }
    }
  }
}
