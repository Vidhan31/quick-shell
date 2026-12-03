pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Bluetooth
import Quickshell.Widgets
import "../theme"
import "../components"

Item {
  id: root

  readonly property var adapter: Bluetooth.defaultAdapter
  readonly property var devices: Bluetooth.devices.values || []
  readonly property bool btEnabled: Boolean(adapter && adapter.enabled)
  readonly property bool isEnabling: Boolean(adapter && adapter.state === BluetoothAdapterState.Enabling)
  readonly property bool isBlocked: Boolean(adapter && adapter.state === BluetoothAdapterState.Blocked)
  property bool advancedOpen: false

  implicitWidth: Theme.popupWidthMd
  readonly property int preferredHeight: Math.min(680, Math.max(560, 32 + bodyCol.height))
  property int popupHeight: 560

  Process {
    id: settingsProcess
    command: ["systemsettings", "kcm_bluetooth"]
  }

  function syncHeight(): void {
    if (bodyCol.height > 0)
      popupHeight = preferredHeight;
  }

  onPreferredHeightChanged: {
    if (bodyCol.height > 0)
      popupHeight = preferredHeight;
  }

  implicitHeight: popupHeight

  function adapterStateText(value: var): string {
    if (!root.adapter) return "Unavailable";
    if (value === BluetoothAdapterState.Disabled) return "Disabled";
    if (value === BluetoothAdapterState.Enabled) return "Enabled";
    if (value === BluetoothAdapterState.Enabling) return "Enabling";
    if (value === BluetoothAdapterState.Disabling) return "Disabling";
    if (value === BluetoothAdapterState.Blocked) return "Blocked by rfkill";
    return "Unknown";
  }

  function adapterStateColor(): color {
    if (!root.adapter) return Theme.red;
    if (root.adapter.state === BluetoothAdapterState.Enabled) return Theme.green;
    if (root.adapter.state === BluetoothAdapterState.Enabling || root.adapter.state === BluetoothAdapterState.Disabling) return Theme.amber;
    if (root.adapter.state === BluetoothAdapterState.Blocked) return Theme.red;
    return Theme.ink3;
  }

  function deviceStateText(value: var): string {
    if (value === BluetoothDeviceState.Disconnected) return "Disconnected";
    if (value === BluetoothDeviceState.Connected) return "Connected";
    if (value === BluetoothDeviceState.Connecting) return "Connecting";
    if (value === BluetoothDeviceState.Disconnecting) return "Disconnecting";
    return "Unknown";
  }

  function deviceStateColor(value: var): color {
    if (value === BluetoothDeviceState.Connected) return Theme.green;
    if (value === BluetoothDeviceState.Connecting || value === BluetoothDeviceState.Disconnecting) return Theme.amber;
    return Theme.ink3;
  }

  function deviceName(device: var): string {
    if (device.name && device.name.length > 0) return device.name;
    if (device.deviceName && device.deviceName.length > 0) return device.deviceName;
    return "Bluetooth device";
  }

  function deviceSubtitle(device: var): string {
    if (device.name && device.name.length > 0 && device.deviceName && device.deviceName.length > 0) return device.deviceName + " · " + device.address;
    return device.address;
  }

  function batteryText(device: var): string {
    return Math.round(device.battery * 100) + "%";
  }

  function openSettings(): void {
    settingsProcess.running = true;
    toast.show("Bluetooth settings requested");
  }

  function connectDevice(device: var): void {
    if (device.blocked) {
      toast.show("Device is blocked");
      return;
    }
    device.connect();
    toast.show("Connection requested");
  }

  function disconnectDevice(device: var): void {
    device.disconnect();
    toast.show("Disconnect requested");
  }

  function pairDevice(device: var): void {
    device.pair();
    toast.show("Pairing requested");
  }

  function cancelPairDevice(device: var): void {
    device.cancelPair();
    toast.show("Pairing cancellation requested");
  }

  function forgetDevice(device: var, row: var): void {
    device.forget();
    row.confirmingForget = false;
    toast.show("Forget requested");
  }

  PopupCard {
    anchors.fill: parent
    Flickable {
      id: flick
      anchors.fill: parent
      contentWidth: width
      contentHeight: bodyCol.height
      clip: true

      Column {
        id: bodyCol
        width: parent.width
        spacing: 10

        PopupHeader {
          width: parent.width
          title: "Bluetooth"
          subtitle: root.btEnabled ? (root.adapter.discovering ? "Scanning…" : root.adapter.name) : root.adapterStateText(root.adapter ? root.adapter.state : null)

          IconButton {
            visible: root.btEnabled
            glyph: "󰑓"
            fs: Theme.iconSm
            btnSize: 24
            spinning: root.adapter ? root.adapter.discovering : false
            tooltip: (root.adapter && root.adapter.discovering) ? "Stop scanning" : "Scan for devices"
            onClicked: {
              if (root.adapter) root.adapter.discovering = !root.adapter.discovering;
            }
          }

          IconButton {
            glyph: "󰒓"
            fg: Theme.ink3
            fs: Theme.iconSm
            btnSize: 24
            tooltip: "Bluetooth settings"
            onClicked: root.openSettings()
          }

          ToggleSwitch {
            visible: root.btEnabled
            on: root.btEnabled
            enabledSwitch: root.adapter ? !root.isBlocked : false
            tooltip: root.btEnabled ? "Bluetooth enabled" : "Bluetooth disabled"
            onToggled: {
              if (root.adapter) root.adapter.enabled = !root.adapter.enabled;
            }
          }
        }

        Hairline { width: parent.width }

        Item {
          visible: !root.btEnabled
          width: parent.width
          height: Math.max(300, flick.height - 52)

          ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 320)
            spacing: 12

            Text {
              Layout.fillWidth: true
              text: root.isBlocked ? "BLUETOOTH BLOCKED" : (root.isEnabling ? "ENABLING" : (!root.adapter ? "BLUETOOTH UNAVAILABLE" : "BLUETOOTH OFF"))
              horizontalAlignment: Text.AlignHCenter
              font.family: Theme.displayFont
              font.pixelSize: Theme.fontXs
              font.weight: Font.DemiBold
              color: root.isBlocked ? Theme.warn : (root.isEnabling ? Theme.accent : Theme.ink3)
            }

            ToggleSwitch {
              Layout.alignment: Qt.AlignHCenter
              implicitWidth: 112
              implicitHeight: 62
              on: root.btEnabled || root.isEnabling
              onColor: Theme.accent
              enabledSwitch: Boolean(root.adapter && !root.isBlocked)
              accessibleName: root.isEnabling ? "Bluetooth enabling" : "Enable Bluetooth"
              tooltip: root.isBlocked ? "Blocked by rfkill" : "Enable Bluetooth"
              onToggled: {
                if (root.adapter) root.adapter.enabled = true;
              }
            }

            Text {
              Layout.fillWidth: true
              text: root.isBlocked ? "Blocked by rfkill. Enable it in system settings." : (root.isEnabling ? "Starting Bluetooth adapter" : (!root.adapter ? "No Bluetooth adapter found" : "Tap to enable Bluetooth"))
              horizontalAlignment: Text.AlignHCenter
              font.family: Theme.textFont
              font.pixelSize: Theme.fontSm
              color: Theme.ink2
              wrapMode: Text.WordWrap
            }
          }
        }

        Column {
          visible: root.btEnabled
          width: parent.width
          spacing: 10

        SectionHeader {
          width: parent.width
          label: "Devices"
          valueText: root.devices ? (root.devices.filter(d => d.connected).length > 0 ? (root.devices.filter(d => d.connected).length + " CONNECTED") : "NONE") : ""
        }

        Repeater {
          model: root.devices

          delegate: SectionCard {
            id: deviceCard
            required property var modelData

            property bool editingAlias: false
            property bool confirmingForget: false

            width: bodyCol.width
            bordered: false
            implicitHeight: deviceContent.implicitHeight + 20

            ColumnLayout {
              id: deviceContent
              anchors.left: parent.left
              anchors.right: parent.right
              anchors.top: parent.top
              anchors.margins: 12
              spacing: 8

              RowLayout {
                Layout.fillWidth: true
                spacing: 10

                IconImage {
                  Layout.preferredWidth: 20
                  Layout.preferredHeight: 20
                  visible: Boolean(deviceCard.modelData.icon)
                  source: deviceCard.modelData.icon ? Quickshell.iconPath(deviceCard.modelData.icon) : ""
                  asynchronous: true
                }

                Text {
                  visible: !deviceCard.modelData.icon || deviceCard.modelData.icon.length === 0
                  text: deviceCard.modelData.connected ? "󰂱" : "󰂯"
                  font.family: Theme.mono
                  font.pixelSize: Theme.iconMd
                  color: Theme.accent
                }

                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 2

                  Text {
                    Layout.fillWidth: true
                    text: deviceCard.editingAlias ? aliasInput.text : root.deviceName(deviceCard.modelData)
                    font.family: Theme.textFont
                    font.pixelSize: Theme.fontBase
                    font.weight: Font.DemiBold
                    color: Theme.ink1
                    elide: Text.ElideRight
                  }

                  Text {
                    Layout.fillWidth: true
                    text: root.deviceSubtitle(deviceCard.modelData)
                    font.family: Theme.textFont
                    font.pixelSize: Theme.fontSm
                    color: Theme.ink3
                    elide: Text.ElideRight
                  }
                }

                Text {
                  text: deviceCard.modelData.batteryAvailable ? root.batteryText(deviceCard.modelData) : ""
                  visible: deviceCard.modelData.batteryAvailable
                  font.family: Theme.mono
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink2
                }
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                  text: root.deviceStateText(deviceCard.modelData.state)
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: root.deviceStateColor(deviceCard.modelData.state)
                }

                Text {
                  text: deviceCard.modelData.pairing ? "Pairing" : (deviceCard.modelData.paired ? "Paired" : "Not paired")
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: deviceCard.modelData.pairing ? Theme.amber : (deviceCard.modelData.paired ? Theme.green : Theme.ink3)
                }

                Text {
                  Layout.fillWidth: true
                  text: (deviceCard.modelData.bonded ? "Bonded" : "")
                    + (deviceCard.modelData.adapter ? " · " + deviceCard.modelData.adapter.adapterId : "")
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink3
                  elide: Text.ElideRight
                }
              }

              RowLayout {
                Layout.fillWidth: true
                visible: deviceCard.editingAlias
                spacing: 8

                Rectangle {
                  Layout.fillWidth: true
                  Layout.preferredHeight: Theme.inputHeight
                  radius: Theme.radiusBase
                  color: Theme.inset
                  border.color: aliasInput.activeFocus ? Theme.accent : Theme.line
                  border.width: 1

                  TextInput {
                    id: aliasInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    text: deviceCard.modelData.name
                    verticalAlignment: TextInput.AlignVCenter
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontBase
                    color: Theme.ink1
                    selectByMouse: true
                    onAccepted: {
                      deviceCard.modelData.name = text;
                    deviceCard.editingAlias = false;
                    toast.show("Alias saved");
                    }
                  }
                }

                TextButton {
                  text: "Save"
                  fg: Theme.green
                  onClicked: {
                    deviceCard.modelData.name = aliasInput.text;
                    deviceCard.editingAlias = false;
                      toast.show("Alias saved");
                  }
                }

                TextButton {
                  text: "Cancel"
                  onClicked: deviceCard.editingAlias = false
                }
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: 2

                TextButton {
                  text: deviceCard.modelData.connected ? "Disconnect" : "Connect"
                  fg: deviceCard.modelData.connected ? Theme.ink2 : Theme.accent
                  onClicked: {
                    if (deviceCard.modelData.connected) root.disconnectDevice(deviceCard.modelData);
                    else root.connectDevice(deviceCard.modelData);
                  }
                }

                TextButton {
                  text: deviceCard.modelData.pairing ? "Cancel pairing" : (deviceCard.modelData.paired ? "Paired" : "Pair")
                  fg: deviceCard.modelData.pairing ? Theme.amber : (deviceCard.modelData.paired ? Theme.ink3 : Theme.accent)
                  onClicked: {
                    if (deviceCard.modelData.pairing) root.cancelPairDevice(deviceCard.modelData);
                    else if (!deviceCard.modelData.paired) root.pairDevice(deviceCard.modelData);
                  }
                }

                TextButton {
                  text: deviceCard.editingAlias ? "Editing" : "Rename"
                  fg: deviceCard.editingAlias ? Theme.ink3 : Theme.ink2
                  onClicked: deviceCard.editingAlias = !deviceCard.editingAlias
                }

                TextButton {
                  text: deviceCard.confirmingForget ? "Confirm forget" : "Forget"
                  fg: deviceCard.confirmingForget ? Theme.red : Theme.ink3
                  onClicked: {
                    if (deviceCard.confirmingForget) root.forgetDevice(deviceCard.modelData, deviceCard);
                    else deviceCard.confirmingForget = true;
                  }
                }
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                  text: "Trusted"
                  Layout.fillWidth: true
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink2
                }

                ToggleSwitch {
                  on: deviceCard.modelData.trusted
                  onToggled: deviceCard.modelData.trusted = !deviceCard.modelData.trusted
                }
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                  text: "Allowed to wake host"
                  Layout.fillWidth: true
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink2
                }

                ToggleSwitch {
                  on: deviceCard.modelData.wakeAllowed
                  onToggled: deviceCard.modelData.wakeAllowed = !deviceCard.modelData.wakeAllowed
                }
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                  text: deviceCard.modelData.blocked ? "Blocked from connecting" : "Allowed to connect"
                  Layout.fillWidth: true
                  font.family: Theme.textFont
                  font.pixelSize: Theme.fontSm
                  color: deviceCard.modelData.blocked ? Theme.red : Theme.ink2
                }

                ToggleSwitch {
                  on: deviceCard.modelData.blocked
                  onColor: Theme.red
                  onToggled: deviceCard.modelData.blocked = !deviceCard.modelData.blocked
                }
              }

              Text {
                Layout.fillWidth: true
                text: deviceCard.modelData.dbusPath
                font.family: Theme.mono
                font.pixelSize: Theme.fontXs
                color: Theme.ink3
                elide: Text.ElideMiddle
              }
            }
          }
        }

        SectionCard {
          width: parent.width
          bordered: true
          implicitHeight: unavailableContent.implicitHeight + 24
          visible: root.devices.length === 0

          ColumnLayout {
            id: unavailableContent
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 8

            Text {
              Layout.fillWidth: true
              text: root.adapter ? "No Bluetooth devices found" : "Bluetooth is unavailable"
              font.family: Theme.displayFont
              font.pixelSize: Theme.fontBase
              font.weight: Font.DemiBold
              color: Theme.ink1
            }

            Text {
              Layout.fillWidth: true
              text: root.adapter ? "Start a scan or pair a device from system settings." : "Start BlueZ or check the system Bluetooth service."
              font.family: Theme.textFont
              font.pixelSize: Theme.fontSm
              color: Theme.ink3
              wrapMode: Text.WordWrap
            }

            TextButton {
              text: "Open Bluetooth settings"
              fg: Theme.accent
              onClicked: root.openSettings()
            }
          }
        }

        SectionCard {
          width: parent.width
          bordered: true
          implicitHeight: advancedContent.implicitHeight + 24
          visible: root.advancedOpen && (root.adapter !== null && root.adapter !== undefined)

          ColumnLayout {
            id: advancedContent
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 8

            Text {
              text: "Adapter options"
              font.family: Theme.displayFont
              font.pixelSize: Theme.fontBase
              font.weight: Font.SemiBold
              font.letterSpacing: -0.1
              color: Theme.ink1
            }

            RowLayout {
              Layout.fillWidth: true
              spacing: 8

              Text {
                text: "Discoverable"
                Layout.fillWidth: true
                font.family: Theme.textFont
                font.pixelSize: Theme.fontSm
                color: Theme.ink2
              }

              ToggleSwitch {
                on: root.adapter ? root.adapter.discoverable : false
                onToggled: {
                  if (root.adapter) root.adapter.discoverable = !root.adapter.discoverable;
                }
              }
            }

            RowLayout {
              Layout.fillWidth: true
              spacing: 8

              Text {
                text: "Discoverable timeout (s)"
                Layout.fillWidth: true
                font.family: Theme.textFont
                font.pixelSize: Theme.fontSm
                color: Theme.ink2
              }

              Rectangle {
                Layout.preferredWidth: 72
                Layout.preferredHeight: Theme.inputHeight
                radius: Theme.radiusBase
                color: Theme.inset

                TextInput {
                  id: discoverableTimeoutInput
                  anchors.fill: parent
                  anchors.leftMargin: 8
                  anchors.rightMargin: 8
                  text: root.adapter ? root.adapter.discoverableTimeout : 0
                  verticalAlignment: TextInput.AlignVCenter
                  font.family: Theme.mono
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink1
                  selectByMouse: true
                  validator: IntValidator { bottom: 0; top: 2147483647 }
                  onActiveFocusChanged: {
                    if (!activeFocus && root.adapter) root.adapter.discoverableTimeout = parseInt(text) || 0;
                  }
                }
              }
            }

            RowLayout {
              Layout.fillWidth: true
              spacing: 8

              Text {
                text: "Pairable timeout (s)"
                Layout.fillWidth: true
                font.family: Theme.textFont
                font.pixelSize: Theme.fontSm
                color: Theme.ink2
              }

              Rectangle {
                Layout.preferredWidth: 72
                Layout.preferredHeight: Theme.inputHeight
                radius: Theme.radiusBase
                color: Theme.inset

                TextInput {
                  id: pairableTimeoutInput
                  anchors.fill: parent
                  anchors.leftMargin: 8
                  anchors.rightMargin: 8
                  text: root.adapter ? root.adapter.pairableTimeout : 0
                  verticalAlignment: TextInput.AlignVCenter
                  font.family: Theme.mono
                  font.pixelSize: Theme.fontSm
                  color: Theme.ink1
                  selectByMouse: true
                  validator: IntValidator { bottom: 0; top: 2147483647 }
                  onActiveFocusChanged: {
                    if (!activeFocus && root.adapter) root.adapter.pairableTimeout = parseInt(text) || 0;
                  }
                }
              }
            }

            Text {
              Layout.fillWidth: true
              text: "0 means the adapter remains discoverable or pairable indefinitely."
              font.family: Theme.textFont
              font.pixelSize: Theme.fontSm
              color: Theme.ink3
              wrapMode: Text.WordWrap
            }

            Hairline { Layout.fillWidth: true }

            Text {
              Layout.fillWidth: true
              text: root.adapter ? root.adapter.dbusPath : ""
              font.family: Theme.mono
              font.pixelSize: Theme.fontXs
              color: Theme.ink3
              elide: Text.ElideMiddle
            }
          }
        }

        TextButton {
          Layout.alignment: Qt.AlignHCenter
          text: root.advancedOpen ? "Hide adapter options" : "Show adapter options"
          fg: Theme.ink2
          visible: root.adapter !== null && root.adapter !== undefined
          onClicked: root.advancedOpen = !root.advancedOpen
        }
        }
      }
    }
  }

  Toast {
    id: toast
  }

  Component.onCompleted: root.syncHeight()
}
