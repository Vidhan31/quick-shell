pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import "../theme"

PopupWindow {
  id: root

  property Item currentTarget: null
  property string text: ""
  property string subtext: ""
  property bool tipVisible: false
  property string placement: "floating"
  property int delayMs: placement === "bar" ? 200 : 350

  color: "transparent"
  visible: tipVisible && currentTarget !== null
  implicitWidth: tipBox.implicitWidth
  implicitHeight: tipBox.implicitHeight

  anchor.item: currentTarget
  anchor.edges: placement === "bar" ? Edges.Bottom : (Edges.Top | Edges.Left)
  anchor.gravity: placement === "bar" ? Edges.Bottom : (Edges.Top | Edges.Right)
  anchor.margins.top: placement === "bar" ? 6 : 0
  anchor.adjustment: placement === "bar" ? PopupAdjustment.SlideX : (PopupAdjustment.Flip | PopupAdjustment.Slide)

  Timer {
    id: delayTimer
    interval: root.delayMs
    repeat: false
    onTriggered: {
      if (root.currentTarget && root.text.length > 0) {
        if (root.currentTarget.Window && root.currentTarget.Window.window && root.currentTarget.Window.window.screen) {
          root.screen = root.currentTarget.Window.window.screen;
        }
        root.tipVisible = true;
        Qt.callLater(() => {
          if (root.tipVisible && root.currentTarget) {
            root.anchor.updateAnchor();
          }
        });
      }
    }
  }

  function show(item: Item, mainText: string, sub: string): void {
    if (!item || !mainText) {
      hide();
      return;
    }
    currentTarget = item;
    text = mainText;
    subtext = sub || "";
    tipVisible = false;
    delayTimer.restart();
  }

  function hide(): void {
    delayTimer.stop();
    tipVisible = false;
    currentTarget = null;
  }

  TooltipCard {
    id: tipBox
    anchors.fill: parent
    opacity: root.tipVisible ? 1 : 0
    text: root.text
    subtext: root.subtext

    Behavior on opacity {
      OpacityAnimator { duration: Theme.durationFast }
    }
  }
}
