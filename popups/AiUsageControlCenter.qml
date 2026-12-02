pragma ComponentBehavior: Bound
// Fixed 620 height avoids resizing the mapped Wayland popup surface on tab change.
import QtQuick
import QtQuick.Layouts
import "../theme"
import "../components"
import "ai"
import "ai/AiUsageLogic.js" as Logic

Item {
  id: root

  property var aiUsage: null
  property var ocMonitor: aiUsage ? aiUsage.oc : null
  property var agyMonitor: aiUsage ? aiUsage.agy : null
  property var pricing: aiUsage ? aiUsage.pricing : null
  property var barWindow: null
  property var popupWindow: null

  signal triggerRefreshAll()

  property int currentTab: 0
  property int selectedMonths: 1
  readonly property var monthOptions: [1, 3, 6, 12]

  property int overviewChartPeriod: 2
  property int ocChartPeriod: 2
  property int agyChartPeriod: 2

  function selectMonths(m: int): void {
    root.selectedMonths = m;
    root.syncRange();
  }

  function syncRange(): void {
    const days = Logic.monthsToDays(root.selectedMonths);
    const monitors = [root.ocMonitor, root.agyMonitor];
    for (let i = 0; i < monitors.length; ++i) {
      const mon = monitors[i];
      if (mon && mon.lastDays !== undefined && mon.lastDays !== days) {
        mon.setLastDays(days);
      }
    }
  }

  Component.onCompleted: {
    if (root.ocMonitor && root.ocMonitor.lastDays !== undefined) {
      root.selectedMonths = Logic.daysToMonths(root.ocMonitor.lastDays);
    }
  }

  implicitWidth: Theme.popupWidthMd
  implicitHeight: 620

  readonly property bool busy: (root.ocMonitor ? root.ocMonitor.busy : false) || (root.agyMonitor ? root.agyMonitor.busy : false)
  readonly property string ocError: root.ocMonitor ? root.ocMonitor.error : ""
  readonly property string agyError: root.agyMonitor ? root.agyMonitor.error : ""
  readonly property string ocUpdated: (root.ocMonitor && root.ocMonitor.lastRefresh !== "") ? root.ocMonitor.lastRefresh : "never"
  readonly property string agyUpdated: (root.agyMonitor && root.agyMonitor.lastRefresh !== "") ? root.agyMonitor.lastRefresh : "never"

  function money(value: double): string {
    return Logic.formatMoney(value);
  }

  function compactWithOc(value: double): string {
    return Logic.compactWith(root.ocMonitor, value);
  }

  function compactWithAgy(value: double): string {
    return Logic.compactWith(root.agyMonitor, value);
  }

  readonly property var ocModelRows: Logic.mapModelRows(root.ocMonitor, "oc")
  readonly property var agyModelRows: Logic.mapModelRows(root.agyMonitor, "agy")
  readonly property var combinedModels: root.ocModelRows.concat(root.agyModelRows).slice().sort(function (a, b) { return b.raw - a.raw; })
  readonly property var agySourceRows: Logic.mapSourceRows(root.agyMonitor)

  readonly property var recentConversations: {
    const tick = root.pricing ? root.pricing.modelCount : 0;
    void(tick);
    return Logic.mergeRecentConversations([root.ocMonitor, root.agyMonitor], root.pricing, 20);
  }

  readonly property var donutPeriods: Logic.donutPeriods(root.selectedMonths)
  readonly property var overviewChartData: Logic.buildCombinedChartData(root.ocMonitor, root.agyMonitor, root.overviewChartPeriod, root.selectedMonths)
  readonly property var ocChartData: Logic.buildSingleChartData(root.ocMonitor, root.ocChartPeriod, root.selectedMonths)
  readonly property var agyChartData: Logic.buildSingleChartData(root.agyMonitor, root.agyChartPeriod, root.selectedMonths)

  // Reading pricing.modelCount subscribes this block to the pricing
  // plugin's dataChanged, so rows recompute when the index loads/refreshes.
  readonly property var costRows: {
    const tick = root.pricing ? root.pricing.modelCount : 0;
    void(tick);
    return Logic.buildCostRows(root.ocModelRows.concat(root.agyModelRows), root.pricing);
  }

  readonly property double ocHypo: Logic.sumHypo(root.costRows, "oc")
  readonly property double agyHypo: Logic.sumHypo(root.costRows, "agy")
  readonly property double totalHypo: root.ocHypo + root.agyHypo
  readonly property double totalSavings: Logic.sumSavings(root.costRows, "all")
  readonly property string pricingStatus: Logic.formatPricingStatus(root.pricing)

  readonly property var providerSummaries: [
    { label: "OpenCode", cost: root.ocHypo },
    { label: "Antigravity", cost: root.agyHypo }
  ]

  readonly property var errorEntries: [
    { label: "OpenCode", error: root.ocError },
    { label: "Antigravity", error: root.agyError }
  ]

  readonly property var segItems: [
    { label: "Overview" },
    { label: "OpenCode" },
    { label: "Antigravity" },
    { label: "Cost" }
  ]

  PopupCard {
    id: card
    anchors.fill: parent

    ColumnLayout {
      anchors.fill: parent
      spacing: 0

      RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 34
        spacing: 8

        SegmentedControl {
          Layout.fillWidth: true
          items: root.segItems
          current: root.currentTab
          onSelected: index => root.currentTab = index
        }

        IconButton {
          glyph: "󰑓"
          fs: 14
          spinning: root.busy
          tooltip: "Refresh AI usage"
          tooltipSub: "Fetch latest token counters"
          onClicked: root.triggerRefreshAll()
        }
      }

      Item { Layout.preferredHeight: 6; Layout.fillWidth: true }

      RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 24
        spacing: 6

        Row {
          spacing: 6
          Layout.alignment: Qt.AlignVCenter

          Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Rolling window"
            font.pixelSize: Theme.fontSm
            font.family: Theme.mono
            color: Theme.ink3
          }

          Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "· " + (root.selectedMonths === 1 ? "30 days" : (root.selectedMonths + " months"))
            font.pixelSize: Theme.fontSm
            font.family: Theme.mono
            color: Theme.ink2
          }
        }

        Item { Layout.fillWidth: true }

        Row {
          spacing: 3
          Layout.alignment: Qt.AlignVCenter

          Repeater {
            model: root.monthOptions

            FilterPill {
              id: uPill
              required property var modelData
              required property int index

              text: uPill.modelData + "m"
              selected: uPill.modelData === root.selectedMonths
              accessibleName: uPill.modelData + " month rolling window"
              tooltip: uPill.modelData + " month window"
              tooltipSub: "Show usage for last " + (uPill.modelData * 30) + " days"
              onClicked: root.selectMonths(uPill.modelData)
            }
          }
        }
      }

      Item { Layout.preferredHeight: 8; Layout.fillWidth: true }

      StackLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        currentIndex: root.currentTab

        OverviewTab {
          Layout.fillWidth: true
          Layout.fillHeight: true
          periods: root.donutPeriods
          selectedMonths: root.selectedMonths
          selectedPeriod: root.overviewChartPeriod
          onPeriodSelected: idx => root.overviewChartPeriod = idx
          chartData: root.overviewChartData
          recentConversations: root.recentConversations
          primaryDaily: root.ocMonitor ? root.ocMonitor.dailyUsage : []
          secondaryDaily: root.agyMonitor ? root.agyMonitor.dailyUsage : []
          combinedModels: root.combinedModels
          statusSummary: "OpenCode updated " + root.ocUpdated + "  ·  Antigravity updated " + root.agyUpdated
          errorEntries: root.errorEntries
          compactFn: v => root.compactWithOc(v)
          moneyFn: v => root.money(v)
        }

        ProviderUsageTab {
          Layout.fillWidth: true
          Layout.fillHeight: true
          active: root.currentTab === 1
          mode: "opencode"
          donutTitle: "OpenCode breakdown"
          modelsTitle: "OpenCode models"
          showCacheWrite: true
          includeMoney: true
          periods: root.donutPeriods
          selectedMonths: root.selectedMonths
          selectedPeriod: root.ocChartPeriod
          onPeriodSelected: idx => root.ocChartPeriod = idx
          chartData: root.ocChartData
          dailyUsage: root.ocMonitor ? root.ocMonitor.dailyUsage : []
          modelRows: root.ocModelRows
          updatedText: root.ocUpdated
          errorText: root.ocError
          compactFn: v => root.compactWithOc(v)
          moneyFn: v => root.money(v)
        }

        ProviderUsageTab {
          Layout.fillWidth: true
          Layout.fillHeight: true
          active: root.currentTab === 2
          mode: "antigravity"
          donutTitle: "Antigravity breakdown"
          modelsTitle: "Antigravity models"
          showCacheWrite: false
          includeMoney: false
          periods: root.donutPeriods
          selectedMonths: root.selectedMonths
          selectedPeriod: root.agyChartPeriod
          onPeriodSelected: idx => root.agyChartPeriod = idx
          chartData: root.agyChartData
          dailyUsage: root.agyMonitor ? root.agyMonitor.dailyUsage : []
          modelRows: root.agyModelRows
          sourceRows: root.agySourceRows
          updatedText: root.agyUpdated
          errorText: root.agyError
          compactFn: v => root.compactWithAgy(v)
          moneyFn: v => root.money(v)
        }

        CostTab {
          Layout.fillWidth: true
          Layout.fillHeight: true
          active: root.currentTab === 3
          selectedMonths: root.selectedMonths
          totalHypo: root.totalHypo
          totalSavings: root.totalSavings
          providerSummaries: root.providerSummaries
          pricingStatus: root.pricingStatus
          pricingReady: root.pricing ? root.pricing.ready : false
          costRows: root.costRows
          compactFn: v => root.compactWithOc(v)
          moneyFn: v => root.money(v)
          logoFn: p => root.pricing ? root.pricing.logoForProvider(p) : ""
        }
      }
    }
  }
}
