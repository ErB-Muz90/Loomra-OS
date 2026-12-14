import org.wildos.shell as WildOS

// Arranged windows for the tile, through a Loader so a shell still running
// from before the update (without ArrangedWindows) just has no tile. It
// follows the desktop in use on the screen KWin has active, where Quick
// Settings opens.
WildOS.ArrangedWindows {}
