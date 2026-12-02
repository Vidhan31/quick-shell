pragma ComponentBehavior: Bound
import QtQuick
import "../theme"
import "TooltipHelper.js" as TipHost

Item {
  id: root
  signal toggled()
  property bool on: false
  property color onColor: Theme.green
  property bool enabledSwitch: true
  property string tooltip: ""
  property string tooltipSub: ""
  property string accessibleName: tooltip.length > 0 ? tooltip : "Toggle"

  implicitWidth: 58
  implicitHeight: 32
  opacity: root.enabledSwitch ? 1.0 : 0.35
  activeFocusOnTab: root.enabledSwitch

  Accessible.role: Accessible.CheckBox
  Accessible.name: root.accessibleName
  Accessible.checked: root.on

  function updateTip(): void {
    if ((ma.containsMouse || root.activeFocus) && root.tooltip.length > 0 && root.enabledSwitch) {
      TipHost.show(root, root, root.tooltip, root.tooltipSub);
    } else {
      TipHost.hide(root);
    }
  }

  onActiveFocusChanged: updateTip()
  onTooltipChanged: if (ma.containsMouse || root.activeFocus) updateTip()
  Component.onDestruction: TipHost.hide(root)

  Keys.onReturnPressed: event => {
    if (root.enabledSwitch) {
      root.toggled();
      event.accepted = true;
    }
  }
  Keys.onSpacePressed: event => {
    if (root.enabledSwitch) {
      root.toggled();
      event.accepted = true;
    }
  }
  Keys.onLeftPressed: event => {
    if (root.enabledSwitch && root.on) {
      root.toggled();
      event.accepted = true;
    }
  }
  Keys.onRightPressed: event => {
    if (root.enabledSwitch && !root.on) {
      root.toggled();
      event.accepted = true;
    }
  }

  Rectangle {
    anchors.fill: parent
    radius: 5
    color: root.on ? root.onColor : (ma.containsMouse ? Theme.hoverFill : Theme.switchOff)
    border.color: root.activeFocus ? Theme.focusRing : Theme.cardBorder
    border.width: root.activeFocus ? Theme.focusRingWidth : 1
    Behavior on color { ColorAnimation { duration: Theme.durationNormal } }
    Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

    Rectangle {
      id: knob
      width: parent.height * 0.5
      height: parent.height * 0.5
      anchors.verticalCenter: parent.verticalCenter
      x: root.on ? parent.width - width - 9 : 9
      radius: 3
      color: root.on ? Theme.ink1 : Theme.ink3
      rotation: 45
      scale: ma.pressed && root.enabledSwitch ? 0.92 : 1.0

      Behavior on x { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
      Behavior on rotation { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
      Behavior on color { ColorAnimation { duration: Theme.durationNormal } }
      Behavior on scale { NumberAnimation { duration: Theme.durationFast } }
    }
  }

  MouseArea {
    id: ma
    anchors.fill: parent
    hoverEnabled: root.enabledSwitch
    cursorShape: root.enabledSwitch ? Qt.PointingHandCursor : Qt.ArrowCursor
    onContainsMouseChanged: root.updateTip()
    onClicked: {
      if (root.enabledSwitch) {
        TipHost.hide(root);
        root.toggled();
      }
    }
  }
}
