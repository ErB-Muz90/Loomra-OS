pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI

// Properties > Security, as Windows has it: the people and groups who have
// access, and for the one picked, what they are allowed. Edit opens the
// boxes for changing; Properties' OK keeps the changes. Someone who isn't
// the owner can still change them as an administrator.
ColumnLayout {
    id: page

    property url url
    property bool editing: false
    property int picked: 0
    readonly property bool asAdmin: !perms.ownedByMe
    readonly property var current: perms.entries[Math.min(picked, perms.entries.length - 1)] ?? null
    readonly property bool namedEditable: perms.aclSupported && !asAdmin

    spacing: 12

    // Keeps the edited permissions, for Properties' OK.
    function commit() {
        if (editing && perms.dirty) {
            perms.apply(asAdmin);
        }
        editing = false;
    }

    // Windows' permission names over Linux read, write and execute. A
    // folder has to be entered (execute) for anything in it to be read or
    // changed, so its levels carry execute along. Full control is all
    // three; the right to change permissions stays with the owner.
    function levels() {
        const dir = perms.isDir;
        return [
            { text: qsTr("Full control"), bits: 7, drop: dir ? 2 : 1 },
            { text: qsTr("Modify"), bits: dir ? 7 : 6, drop: 2 },
            { text: qsTr("Read & execute"), bits: 5, drop: 1 },
            { text: qsTr("Read"), bits: dir ? 5 : 4, drop: 4 },
            { text: qsTr("Write"), bits: dir ? 3 : 2, drop: 2 }
        ];
    }

    Permissions {
        id: perms
        url: page.url
        onUrlChanged: page.picked = 0
        onApplied: page.editing = false
        onFailed: message => error.text = message
    }

    UI.Menu {
        id: menu
    }

    UI.Label {
        visible: !perms.supported && !perms.loading
        Layout.fillWidth: true
        text: page.url.toString().startsWith("file:")
            ? qsTr("This drive doesn't keep Linux permissions, so everyone who can open the drive can open and change what is on it. Drives formatted as FAT32, exFAT or NTFS, and network folders, work this way.")
            : qsTr("Permissions can only be shown for items stored on this computer.")
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        color: UI.Style.inkMuted
    }

    ColumnLayout {
        visible: perms.supported
        Layout.fillWidth: true
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            UI.Label {
                Layout.preferredWidth: 120
                text: qsTr("Object name")
                color: UI.Style.inkMuted
            }
            UI.Label {
                Layout.fillWidth: true
                text: perms.path
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideNone
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            UI.Label {
                Layout.preferredWidth: 120
                text: qsTr("Owner")
                color: UI.Style.inkMuted
            }
            UI.Label {
                text: perms.entries.length > 0 ? perms.entries[0].display : ""
            }
            UI.LinkButton {
                id: ownerLink
                size: 13
                text: qsTr("Change")
                enabled: !perms.busy
                onClicked: {
                    menu.entries = perms.accounts().filter(a => a.kind === "user" && a.name !== perms.owner).map(a => ({
                        text: a.display,
                        icon: "account",
                        run: () => perms.changeOwner(a.name)
                    }));
                    if (menu.entries.length === 0) {
                        menu.entries = [{ text: qsTr("No one else has an account on this computer"), enabled: false }];
                    }
                    menu.popup(ownerLink, 0, ownerLink.height + 4);
                }
            }
            Item { Layout.fillWidth: true }
        }

        UI.Label {
            text: qsTr("Group or user names")
            font.weight: UI.Style.weightSemiBold
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: names.implicitHeight + 8
            radius: UI.Style.radiusSm
            color: UI.Style.surfaceSunken
            border.width: 1
            border.color: UI.Style.borderField

            Column {
                id: names
                x: 4
                y: 4
                width: parent.width - 8
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Group or user names")

                Repeater {
                    model: perms.entries

                    delegate: T.AbstractButton {
                        id: nameRow

                        required property var modelData
                        required property int index
                        readonly property bool chosen: index === page.picked

                        width: names.width
                        implicitHeight: 32
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.display
                        Accessible.selected: chosen
                        onClicked: page.picked = index
                        Keys.onDownPressed: page.picked = Math.min(perms.entries.length - 1, page.picked + 1)
                        Keys.onUpPressed: page.picked = Math.max(0, page.picked - 1)

                        background: Rectangle {
                            radius: UI.Style.radiusMenuRow
                            color: nameRow.chosen ? UI.Style.accentSelected : nameRow.hovered ? UI.Style.surfaceHover : "transparent"

                            UI.FocusRing {
                                visible: nameRow.visualFocus
                                targetRadius: UI.Style.radiusMenuRow
                            }
                        }

                        contentItem: Item {
                            UI.Icon {
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                name: nameRow.modelData.kind === "owner" || nameRow.modelData.kind === "user" ? "account" : nameRow.modelData.kind === "other" ? "globe" : "people"
                                size: 16
                            }
                            UI.Label {
                                x: 34
                                width: parent.width - x - 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: nameRow.modelData.kind === "owner" ? qsTr("%1, owner").arg(nameRow.modelData.display)
                                    : nameRow.modelData.kind === "group" ? qsTr("%1, the item's group").arg(nameRow.modelData.display)
                                    : nameRow.modelData.display
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: page.editing && page.namedEditable
            Layout.fillWidth: true
            spacing: 8

            Item { Layout.fillWidth: true }

            UI.Button {
                id: addButton
                text: qsTr("Add…")
                onClicked: {
                    const taken = perms.entries.map(e => e.kind + ":" + e.name);
                    const people = perms.accounts().filter(a => !taken.includes(a.kind + ":" + a.name) && !(a.kind === "user" && a.name === perms.owner));
                    const entries = people.map(a => ({
                        text: a.display,
                        icon: a.kind === "user" ? "account" : "people",
                        run: () => {
                            perms.addEntry(a.kind, a.name);
                            page.picked = perms.entries.findIndex(e => e.kind === a.kind && e.name === a.name);
                        }
                    }));
                    menu.entries = entries.length > 0 ? entries : [{ text: qsTr("Everyone on this computer is already listed"), enabled: false }];
                    menu.popup(addButton, 0, addButton.height + 4);
                }
            }
            UI.Button {
                text: qsTr("Remove")
                enabled: !!page.current && (page.current.kind === "user" || page.current.kind === "namedgroup")
                onClicked: {
                    perms.removeEntry(page.current.key);
                    page.picked = 0;
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: page.current ? qsTr("Permissions for %1").arg(page.current.kind === "other" ? qsTr("everyone else") : page.current.display) : ""
                font.weight: UI.Style.weightSemiBold
                elide: Text.ElideRight
            }
            UI.Label {
                text: qsTr("Allow")
                color: UI.Style.inkMuted
            }
        }

        Repeater {
            model: page.current ? page.levels() : []

            delegate: RowLayout {
                id: level

                required property var modelData
                readonly property int bits: page.current ? page.current.bits : 0
                readonly property bool allowed: (bits & modelData.bits) === modelData.bits
                // Named people and groups can only be changed by the owner;
                // through the administrator path only the bits are set.
                readonly property bool changeable: page.editing && !perms.busy && (page.namedEditable || page.current.kind === "owner" || page.current.kind === "group" || page.current.kind === "other")

                Layout.fillWidth: true
                spacing: 12

                UI.Label {
                    Layout.fillWidth: true
                    text: level.modelData.text
                }
                UI.CheckBox {
                    Accessible.name: qsTr("Allow %1").arg(level.modelData.text)
                    enabled: level.changeable
                    checked: level.allowed
                    onToggled: perms.setBits(page.current.key, checked ? (level.bits | level.modelData.bits) : (level.bits & ~level.modelData.drop))
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("Administrators can always open and change it.")
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
        }

        UI.Label {
            id: error
            visible: text.length > 0
            Layout.fillWidth: true
            size: 12
            color: UI.Style.danger
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Label {
            visible: page.editing && page.asAdmin && perms.entries.some(e => e.kind === "user" || e.kind === "namedgroup")
            Layout.fillWidth: true
            text: qsTr("Only %1, who owns it, can change the permissions of the people and groups added to it.").arg(perms.owner)
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        RowLayout {
            visible: !page.editing
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("To change permissions, select Edit.")
                wrapMode: Text.Wrap
            }
            UI.Button {
                text: qsTr("Edit…")
                iconName: page.asAdmin ? "shield" : ""
                enabled: !perms.loading && !perms.busy
                onClicked: {
                    error.text = "";
                    page.editing = true;
                }
            }
        }

        UI.Label {
            visible: page.editing
            Layout.fillWidth: true
            text: page.asAdmin ? qsTr("Your changes are kept when you select OK, after an administrator's password.") : qsTr("Your changes are kept when you select OK.")
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }
}
