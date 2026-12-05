// Chrysalis SDDM R2 — Pure Qt6 Animated Video Greeter (0px Sharp Editorial Dock, Zero Heavy Shadows)
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

Rectangle {
    id: root
    width: 1920
    height: 1080
    color: cBg

    function cfgStr(key, fallback) {
        if (typeof config === "undefined" || !config) return fallback
        if (typeof config.stringValue === "function") {
            var v = config.stringValue(key)
            return (v !== undefined && v !== null && String(v).length > 0) ? String(v) : fallback
        }
        return (config[key] !== undefined && String(config[key]).length > 0) ? String(config[key]) : fallback
    }

    function cfgInt(key, fallback) {
        if (typeof config === "undefined" || !config) return fallback
        if (typeof config.intValue === "function") {
            var v = config.intValue(key)
            return (v !== undefined && v > 0) ? v : fallback
        }
        var n = Number(config[key])
        return (!isNaN(n) && n > 0) ? n : fallback
    }

    property color cBg:        cfgStr("bgColor", "#130d07")
    property color cPanel:     cfgStr("panelColor", "#d6130d07")
    property color cSurface:   cfgStr("surfaceColor", "#e6251e17")
    property color cHover:     cfgStr("surfaceHover", "#f0302921")
    property color cFg:        cfgStr("fgColor", "#ede0d4")
    property color cMuted:     cfgStr("fgMuted", "#d3c4b4")
    property color cDim:       cfgStr("fgDim", "#9c8e80")
    property color cAccent:    cfgStr("accentColor", "#f6bc70")
    property color cAccentFg:  cfgStr("accentFg", "#462a00")
    property color cSecondary: cfgStr("secondaryColor", "#dec2a2")
    property color cBorder:    cfgStr("borderColor", "#4f4539")
    property color cError:     cfgStr("errorColor", "#ffb4ab")

    property int userIndex: (typeof userModel !== "undefined" && userModel && userModel.lastIndex >= 0) ? userModel.lastIndex : 0
    property int sessionIndex: (typeof sessionModel !== "undefined" && sessionModel && sessionModel.lastIndex >= 0) ? sessionModel.lastIndex : 0
    property string errorText: ""
    property bool loggingIn: false
    property bool capsOn: (typeof keyboard !== "undefined" && keyboard && keyboard.capsLock) ? true : false

    // Bundled external fonts (only fonts actually rendered)
    FontLoader { id: serifFont; source: Qt.resolvedUrl("fonts/InstrumentSerif-Regular.ttf") }
    FontLoader { id: monoFont; source: Qt.resolvedUrl("fonts/JetBrainsMono-Regular.ttf") }
    FontLoader { id: monoBoldFont; source: Qt.resolvedUrl("fonts/JetBrainsMono-Bold.ttf") }

    // Hidden ListViews (opacity 0, not visible:false) ensure delegates always instantiate for SDDM models
    ListView {
        id: userHelper
        opacity: 0
        enabled: false
        width: 100; height: 100; z: -100
        model: typeof userModel !== "undefined" ? userModel : null
        currentIndex: root.userIndex
        delegate: Item {
            property string uName: model.realName || model.name || ""
            property string uLogin: model.name || ""
        }
    }

    ListView {
        id: sessionHelper
        opacity: 0
        enabled: false
        width: 100; height: 100; z: -100
        model: typeof sessionModel !== "undefined" ? sessionModel : null
        currentIndex: root.sessionIndex
        delegate: Item {
            property string sName: model.name || ""
        }
    }

    function currentUserLogin() {
        if (userHelper.currentItem && userHelper.currentItem.uLogin && userHelper.currentItem.uLogin.length > 0)
            return userHelper.currentItem.uLogin
        if (typeof userModel !== "undefined" && userModel && userModel.lastUser && userModel.lastUser.length > 0)
            return userModel.lastUser
        return ""
    }

    function currentUserDisplay() {
        if (userHelper.currentItem && userHelper.currentItem.uName && userHelper.currentItem.uName.length > 0)
            return userHelper.currentItem.uName
        var login = currentUserLogin()
        return login.length > 0 ? login : "USER"
    }

    function currentSessionDisplay() {
        if (sessionHelper.currentItem && sessionHelper.currentItem.sName && sessionHelper.currentItem.sName.length > 0)
            return sessionHelper.currentItem.sName
        return "DEFAULT"
    }

    // ── Instant First-Frame Static Fallback (hidden once video renders to avoid overdraw) ──
    Image {
        id: fallbackBg
        anchors.fill: parent
        source: Qt.resolvedUrl(cfgStr("fallbackImage", "assets/fallback.png"))
        fillMode: Image.PreserveAspectCrop
        smooth: true
        asynchronous: false
        visible: !bgVideo.visible
    }

    // ── Hardware-Accelerated Qt6 Looping Background Video ──
    MediaPlayer {
        id: bgPlayer
        source: Qt.resolvedUrl(cfgStr("videoSource", "assets/bg.mp4"))
        videoOutput: bgVideo
        loops: MediaPlayer.Infinite
        autoPlay: true
        onErrorOccurred: (error, errorString) => {
            bgVideo.visible = false
        }
    }

    VideoOutput {
        id: bgVideo
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
        visible: bgPlayer.hasVideo
    }

    // ── Theme-Derived Horizontal Editorial Gradient Scrim ──
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: Qt.rgba(cBg.r, cBg.g, cBg.b, 0.78) }
            GradientStop { position: 0.34; color: Qt.rgba(cBg.r, cBg.g, cBg.b, 0.46) }
            GradientStop { position: 0.65; color: Qt.rgba(cBg.r, cBg.g, cBg.b, 0.12) }
            GradientStop { position: 1.00; color: Qt.rgba(cBg.r, cBg.g, cBg.b, 0.06) }
        }
    }

    // ── Asymmetric Left Architectural Dock (Sharp 0px, Hairline Accent Border) ──
    Rectangle {
        id: leftDock
        width: Math.min(cfgInt("panelWidth", 400), Math.round(parent.width * 0.36))
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: cPanel
        radius: 0

        // Crisp 1px right vertical hairline
        Rectangle {
            width: 1
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            color: cBorder
        }

        // Top 3px lantern-gold signature bar
        Rectangle {
            height: 3
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            color: cAccent
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 38
            anchors.rightMargin: 38
            anchors.topMargin: 52
            anchors.bottomMargin: 34
            spacing: 0

            // ── Editorial Clock & Date Block ──
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 152

                Column {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    spacing: 6

                    Text {
                        id: clockText
                        text: Qt.formatTime(new Date(), cfgStr("clockFormat", "HH:mm"))
                        font.family: serifFont.name
                        font.pixelSize: 96
                        color: cFg
                        lineHeight: 0.9
                    }

                    Text {
                        id: dateText
                        text: Qt.formatDate(new Date(), cfgStr("dateFormat", "dddd  ·  dd MMMM yyyy")).toUpperCase()
                        font.family: monoFont.name
                        font.pixelSize: 12
                        font.letterSpacing: 1.6
                        color: cAccent
                    }

                    Rectangle {
                        width: 56
                        height: 2
                        color: cAccent
                        anchors.left: parent.left
                    }
                }
            }

            Item { Layout.fillHeight: true }

            // ── Authentication Block ──
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14

                // User Selector Row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: "USER"
                        font.family: monoBoldFont.name
                        font.pixelSize: 10
                        font.letterSpacing: 1.8
                        color: cDim
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        visible: userHelper.count > 1
                        width: 24; height: 24; radius: 0
                        color: prevUserMa.containsMouse ? cHover : "transparent"
                        border.width: 1; border.color: cBorder
                        Text { anchors.centerIn: parent; text: "<"; font.family: monoBoldFont.name; font.pixelSize: 11; color: cMuted }
                        MouseArea {
                            id: prevUserMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: root.userIndex = (root.userIndex - 1 + userHelper.count) % userHelper.count
                        }
                    }

                    Text {
                        id: userNameLabel
                        text: root.currentUserDisplay().toUpperCase()
                        font.family: monoBoldFont.name
                        font.pixelSize: 13
                        font.letterSpacing: 1.2
                        color: cFg
                    }

                    Rectangle {
                        visible: userHelper.count > 1
                        width: 24; height: 24; radius: 0
                        color: nextUserMa.containsMouse ? cHover : "transparent"
                        border.width: 1; border.color: cBorder
                        Text { anchors.centerIn: parent; text: ">"; font.family: monoBoldFont.name; font.pixelSize: 11; color: cMuted }
                        MouseArea {
                            id: nextUserMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: root.userIndex = (root.userIndex + 1) % userHelper.count
                        }
                    }
                }

                // Sharp 0px Passphrase Field (uses Translate transform so ColumnLayout never fights shakeAnim)
                Rectangle {
                    id: passBox
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    radius: 0
                    color: cSurface
                    border.width: passwordField.activeFocus ? 2 : 1
                    border.color: root.errorText.length > 0 ? cError : (passwordField.activeFocus ? cAccent : cBorder)

                    transform: Translate {
                        id: shakeTx
                        x: 0
                    }

                    Rectangle {
                        width: 3
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        color: root.errorText.length > 0 ? cError : cAccent
                        visible: passwordField.activeFocus || root.errorText.length > 0
                    }

                    TextInput {
                        id: passwordField
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: TextInput.Password
                        passwordCharacter: "■"
                        font.family: monoFont.name
                        font.pixelSize: 14
                        color: cFg
                        selectionColor: cAccent
                        selectedTextColor: cAccentFg
                        focus: true
                        enabled: !root.loggingIn

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "PASSPHRASE"
                            font.family: monoFont.name
                            font.pixelSize: 12
                            font.letterSpacing: 1.6
                            color: cDim
                            visible: passwordField.text.length === 0
                        }

                        onTextChanged: {
                            if (root.errorText.length > 0) root.errorText = ""
                        }

                        Keys.onReturnPressed: doLogin()
                        Keys.onEnterPressed: doLogin()
                    }

                    SequentialAnimation {
                        id: shakeAnim
                        NumberAnimation { target: shakeTx; property: "x"; to: -8; duration: 45 }
                        NumberAnimation { target: shakeTx; property: "x"; to: 8; duration: 45 }
                        NumberAnimation { target: shakeTx; property: "x"; to: -5; duration: 40 }
                        NumberAnimation { target: shakeTx; property: "x"; to: 0; duration: 40 }
                    }
                }

                // Error / CapsLock status strip
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.errorText.length > 0 || root.capsOn
                    spacing: 8

                    Text {
                        visible: root.errorText.length > 0
                        text: root.errorText
                        font.family: monoFont.name
                        font.pixelSize: 11
                        color: cError
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        visible: root.capsOn
                        text: "CAPS LOCK"
                        font.family: monoBoldFont.name
                        font.pixelSize: 10
                        font.letterSpacing: 1.2
                        color: cAccent
                    }
                }

                // Sign In Primary Button (Sharp 0px Lantern Gold)
                Rectangle {
                    id: loginBtn
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    radius: 0
                    color: loginMa.pressed ? cSecondary : (loginMa.containsMouse ? Qt.lighter(cAccent, 1.07) : cAccent)
                    opacity: root.loggingIn ? 0.65 : 1.0

                    Text {
                        anchors.centerIn: parent
                        text: root.loggingIn ? "AUTHENTICATING..." : "SIGN IN"
                        font.family: monoBoldFont.name
                        font.pixelSize: 12
                        font.letterSpacing: 2.0
                        color: cAccentFg
                    }

                    MouseArea {
                        id: loginMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: doLogin()
                    }
                }
            }

            Item { Layout.fillHeight: true }

            // ── Bottom Controls: Session Switcher + Power Actions ──
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    radius: 0
                    color: sessionMa.containsMouse ? cHover : cSurface
                    border.width: 1
                    border.color: sessionMa.containsMouse ? cAccent : cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12

                        Text {
                            text: "SESSION"
                            font.family: monoBoldFont.name
                            font.pixelSize: 10
                            font.letterSpacing: 1.5
                            color: cDim
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: root.currentSessionDisplay().toUpperCase()
                            font.family: monoBoldFont.name
                            font.pixelSize: 11
                            font.letterSpacing: 1.0
                            color: cAccent
                        }
                    }

                    MouseArea {
                        id: sessionMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (sessionHelper.count > 1) {
                                root.sessionIndex = (root.sessionIndex + 1) % sessionHelper.count
                            }
                        }
                    }
                }

                // Power Action Row (Sharp 0px Architectural Buttons)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: [
                            { label: "SLEEP",  enabled: sddm.canSuspend,  danger: false, act: function() { sddm.suspend() } },
                            { label: "REBOOT", enabled: sddm.canReboot,   danger: false, act: function() { sddm.reboot() } },
                            { label: "POWER",  enabled: sddm.canPowerOff, danger: true,  act: function() { sddm.powerOff() } }
                        ]

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            radius: 0
                            visible: modelData.enabled
                            color: pwrMa.containsMouse ? (modelData.danger ? cError : cAccent) : cSurface
                            border.width: 1
                            border.color: pwrMa.containsMouse ? (modelData.danger ? cError : cAccent) : cBorder

                            Text {
                                anchors.centerIn: parent
                                text: modelData.label
                                font.family: monoBoldFont.name
                                font.pixelSize: 11
                                font.letterSpacing: 1.4
                                color: pwrMa.containsMouse ? cAccentFg : (modelData.danger ? cError : cMuted)
                            }

                            MouseArea {
                                id: pwrMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: modelData.act()
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Bottom-Right Subtle Hostname Watermark ──
    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 28
        anchors.bottomMargin: 22
        text: ((sddm && sddm.hostName) ? sddm.hostName : "ARCH").toUpperCase() + "  //  ARCH LINUX"
        font.family: monoFont.name
        font.pixelSize: 11
        font.letterSpacing: 2.0
        color: cSecondary
        opacity: 0.78
    }

    // Live Clock Updater (updates once every 10s for low overhead)
    Timer {
        interval: 10000
        running: true
        repeat: true
        onTriggered: {
            var now = new Date()
            clockText.text = Qt.formatTime(now, cfgStr("clockFormat", "HH:mm"))
            dateText.text = Qt.formatDate(now, cfgStr("dateFormat", "dddd  ·  dd MMMM yyyy")).toUpperCase()
        }
    }

    // Safety watchdog so UI never locks up if daemon/test-mode does not emit a login signal
    Timer {
        id: loginWatchdog
        interval: 8000
        repeat: false
        onTriggered: {
            if (root.loggingIn) {
                root.loggingIn = false
                root.errorText = "No response from SDDM daemon."
                passwordField.forceActiveFocus()
            }
        }
    }

    function doLogin() {
        if (root.loggingIn) return
        var loginUser = root.currentUserLogin()
        if (loginUser.length === 0) {
            root.errorText = "No user account selected."
            return
        }
        root.loggingIn = true
        root.errorText = ""
        loginWatchdog.restart()
        sddm.login(loginUser, passwordField.text, root.sessionIndex)
    }

    Connections {
        target: sddm
        function onLoginFailed() {
            loginWatchdog.stop()
            root.loggingIn = false
            root.errorText = "Authentication failed. Try again."
            passwordField.text = ""
            passwordField.forceActiveFocus()
            shakeAnim.restart()
        }
        function onLoginSucceeded() {
            loginWatchdog.stop()
            root.loggingIn = false
        }
    }

    Component.onCompleted: {
        passwordField.forceActiveFocus()
    }
}
