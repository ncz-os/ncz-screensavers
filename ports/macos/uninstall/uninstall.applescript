set ok to button returned of (display dialog "Remove NCZ Black Hole from this Mac?" & return & return & "This deletes the app, the settings app and the screen saver. Your Mac will ask for an administrator password." buttons {"Cancel", "Uninstall"} default button "Uninstall" cancel button "Cancel" with icon note with title "NCZ Black Hole")
set homeDir to POSIX path of (path to home folder)
set restoreScript to (POSIX path of (path to me)) & "Contents/Resources/set-default.sh"
try
	try
		do shell script "bash " & quoted form of restoreScript & " --restore"
	end try
	do shell script "launchctl bootout gui/$(id -u)/com.ncz-os.blackhole.store.idle 2>/dev/null; pkill -x NCZ-BlackHole; rm -rf " & quoted form of (homeDir & "Library/Screen Savers/NCZ Black Hole.saver") & " " & quoted form of (homeDir & "Library/Application Support/ncz-os/blackhole") & " " & quoted form of (homeDir & "Library/Containers/com.ncz-os.blackhole") & " " & quoted form of (homeDir & "Library/Containers/com.ncz-os.blackhole.saver-harness-sandbox") & " " & quoted form of (homeDir & "Library/Containers/com.ncz-os.blackhole.store") & "; defaults delete com.ncz-os.blackhole; defaults delete com.ncz-os.blackhole.store; rm -f " & quoted form of (homeDir & "Library/Preferences/com.ncz-os.blackhole.store.plist") & "; true"
	-- The installer always installs to /Applications and is what writes the /Library/Preferences file.
	do shell script "rm -rf '/Applications/NCZ Black Hole.app' '/Applications/NCZ Black Hole Settings.app' '/Library/Application Support/NCZ Black Hole' /Library/Preferences/com.ncz-os.blackhole.store.plist; pkgutil --forget com.ncz-os.blackhole.pkg; true" with administrator privileges
	display dialog "NCZ Black Hole has been removed." buttons {"OK"} default button "OK" with icon note with title "NCZ Black Hole"
on error errMsg number errNum
	if errNum is not -128 then display dialog "Uninstall failed: " & errMsg buttons {"OK"} default button "OK" with icon stop with title "NCZ Black Hole"
end try
