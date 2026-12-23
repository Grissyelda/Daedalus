# the game's own HUD: guis/hud.gui, with the names DOOM 3's has (a stand-in, not id's file)
mkdir -p "$WORK/content/guis"
cat > "$WORK/content/guis/hud.gui" <<'GUI'
windowDef Desktop
{
	rect	0, 0, 640, 480
	windowDef Health
	{
		rect	20, 440, 120, 24
		text	"gui::player_health"
		textscale	0.3
	}
	windowDef Picked
	{
		rect	20, 200, 300, 24
		visible	0
		text	"gui::itemtext1"
		textscale	0.3
	}
	onNamedEvent itemPickup1
	{
		set "Picked::visible" "1" ;
	}
}
GUI
cp "$REPO/scripts/test/editor/gamehud/gamehud_playing.cfg" "$WORK/content/"
