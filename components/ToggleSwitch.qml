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

  implicitWidth: 42
  implicitHeight: 22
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
    id: track
    anchors.fill: parent
    readonly property int pad: Math.max(3, Math.round(height * 0.14))
    readonly property int knobSize: Math.max(8, height - pad * 2)
    radius: Math.min(Math.round(height * 0.2), 10)
    color: root.on ? (ma.containsMouse ? Qt.lighter(root.onColor, 1.08) : root.onColor) : (ma.containsMouse ? Theme.hoverFill : Theme.switchOff)
    border.color: root.activeFocus ? Theme.focusRing : (root.on ? Qt.rgba(1.0, 1.0, 1.0, 0.18) : Theme.cardBorder)
    border.width: root.activeFocus ? Theme.focusRingWidth : 1
    Behavior on color { ColorAnimation { duration: Theme.durationNormal } }
    Behavior on border.color { ColorAnimation { duration: Theme.durationFast } }

    Rectangle {
      id: knob
      width: track.knobSize
      height: track.knobSize
      anchors.verticalCenter: parent.verticalCenter
      x: root.on ? (parent.width - width - track.pad) : track.pad
      radius: Math.max(2, Math.round(track.radius * 0.7))
      color: root.on ? Theme.ink1 : (ma.containsMouse ? Theme.sliderThumb : Theme.ink3)
      border.color: Qt.rgba(0, 0, 0, 0.22)
      border.width: 1
      scale: ma.pressed && root.enabledSwitch ? 0.92 : 1.0

      Behavior on x { NumberAnimation { duration: Theme.durationNormal; easing.type: Easing.OutCubic } }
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
