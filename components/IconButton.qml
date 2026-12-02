pragma ComponentBehavior: Bound
import QtQuick
import "../theme"
import "TooltipHelper.js" as TipHost

Rectangle {
  id: root
  signal clicked()
  property string glyph: ""
  property int fs: Theme.iconBase
  property color fg: Theme.ink2
  property bool spinning: false
  property bool dimmed: false
  property int btnSize: 30
  property string tooltip: ""
  property string tooltipSub: ""

  implicitWidth: btnSize
  implicitHeight: btnSize
  radius: btnSize / 2
  activeFocusOnTab: !root.dimmed

  color: ma.pressed ? Theme.pressWash : (ma.containsMouse || root.activeFocus) ? Theme.hoverWash : "transparent"
  border.color: root.activeFocus ? Theme.focusRing : "transparent"
  border.width: root.activeFocus ? Theme.focusRingWidth : 0
  Behavior on color { ColorAnimation { duration: Theme.durationFast } }
  Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

  Accessible.role: Accessible.Button
  Accessible.name: root.tooltip.length > 0 ? root.tooltip : root.glyph
  Accessible.description: root.tooltipSub

  function updateTip(): void {
    if ((ma.containsMouse || root.activeFocus) && root.tooltip.length > 0 && !root.dimmed) {
      TipHost.show(root, root, root.tooltip, root.tooltipSub);
    } else {
      TipHost.hide(root);
    }
  }

  onActiveFocusChanged: updateTip()
  onTooltipChanged: if (ma.containsMouse || root.activeFocus) updateTip()
  Component.onDestruction: TipHost.hide(root)

  Keys.onReturnPressed: event => {
    if (!root.dimmed) {
      root.clicked();
      event.accepted = true;
    }
  }
  Keys.onSpacePressed: event => {
    if (!root.dimmed) {
      root.clicked();
      event.accepted = true;
    }
  }

  Text {
    id: ibGlyph
    anchors.centerIn: parent
    text: root.glyph
    font.family: Theme.mono
    font.pixelSize: root.fs
    color: root.dimmed ? Theme.ink3 : ((ma.containsMouse || ma.pressed || root.activeFocus) ? Theme.ink1 : root.fg)
    opacity: root.dimmed ? 0.35 : 1.0
    Behavior on color { ColorAnimation { duration: Theme.durationFast } }
    NumberAnimation on rotation {
      running: root.spinning
      from: 0
      to: 360
      loops: Animation.Infinite
      duration: Theme.durationSpin
    }
  }

  onSpinningChanged: {
    if (!spinning) ibGlyph.rotation = 0;
  }

  MouseArea {
    id: ma
    anchors.fill: parent
    hoverEnabled: !root.dimmed
    cursorShape: root.dimmed ? Qt.ArrowCursor : Qt.PointingHandCursor
    onContainsMouseChanged: root.updateTip()
    onClicked: {
      if (!root.dimmed) {
        TipHost.hide(root);
        root.clicked();
      }
    }
  }
}
