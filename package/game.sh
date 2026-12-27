TITLE="GTA: San Andreas" DISC_ID=SLUS_209.46 DISC_MB=5430 DISC_LAST=data
NEEDS=(data/gta.dat models/gta3.img)
disc_make() { ./ps2import "$1" "$2" && echo "made from the PlayStation 2's disc" > "$2/additions.txt"; }
prepare() { # the PlayStation 2 version has its own settings and saves: its scripts can't go on with those of the PC version
	export GTASA_USER_DIR=$GAMEDIR/saves
	[ ! -f game/additions.txt ] || GTASA_USER_DIR=$GAMEDIR/saves-ps2
	mkdir -p "$GTASA_USER_DIR" || return 1
	[ ! -f "$GTASA_USER_DIR/sa.ini" ] || return 0
	cp sa.ini.default "$GTASA_USER_DIR/sa.ini" || return 1
	[ ! -f game/additions.txt ] || printf 'PS2Graphics=1\nPS2ColourTone=1\nPS2Colours16Bit=1\n' >> "$GTASA_USER_DIR/sa.ini"
}
play() { GTASA_RENDERER=vulkan GTASA_PORT_SELECT=skip GTASA_PORT_NO_MESSAGE_BOX=1 ./gta_sa --data "$GAMEDIR/game"; }
