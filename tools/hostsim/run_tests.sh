#!/bin/bash
#
# Runs the emulator port on the PC (see host_sim.c) through a set of
# scripted tests and checks the results.
#
#   tools/hostsim/run_tests.sh
#   BMMAINFRAME_SYSTEM=~/mvs38j tools/hostsim/run_tests.sh
#
# Operating systems are too big to come with the tests, so without one a small
# disk made for them is IPLed (make_test_disk.py): the terminal, keyboard, alarm,
# typewriter, menu, settings, profiles, web UI requests, USB sticks, sound buffer and the
# updater. BMMAINFRAME_SYSTEM is a folder with MVS 3.8j (its configuration and
# uncompressed disks): it is started, runs a job, and TSO is logged on to from
# the screen and over the network. Its disks aren't changed. BMMAINFRAME_USER is a
# TSO user with no password there (hmvs01).
# BMMAINFRAME_TK5 is a folder with TK5 (MVS 3.8j on 3390 disks): it starts by
# itself, runs a job, and is shut down, which takes three minutes.
# Output, including screenshots (.ppm), goes to tools/hostsim/out/.
#

set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=$HERE/out
SIM=$HERE/build/bmmainframe_sim

make -s -C "$HERE" -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)" || exit 1

rm -rf "$OUT"
mkdir -p "$OUT"

FAILED=0
pass() { echo "PASS  $1"; }
fail() { echo "FAIL  $1: $2"; FAILED=$((FAILED + 1)); }

python3 "$HERE/make_test_disk.py" "$OUT/system/mainframe/test" || exit 1

# system NAME: gives the stand-in SD card out/NAME the test disk's system
system() {
    mkdir -p "$OUT/$1/jobs"
    cp -r "$OUT/system/mainframe" "$OUT/$1/"
}

# run NAME REFRESH CMDLINE SCRIPT: runs the simulator in out/NAME, a
# stand-in SD card.
run() {
    local name=$1 refresh=$2 cmdline=$3 script=$4
    mkdir -p "$OUT/$name"
    (cd "$OUT/$name" && printf "$script" | BMMAINFRAME_REFRESH=$refresh \
        BMMAINFRAME_CMDLINE="root=. $cmdline tn3270=0" "$SIM" > log.txt 2>&1)
}

# check_log NAME REGEX MESSAGE: the log must contain REGEX
check_log() {
    if grep -Eq "$2" "$OUT/$1/log.txt"; then
        pass "$1: $3"
    else
        fail "$1" "$3 (see out/$1/log.txt)"
    fi
}

# check_nolog NAME REGEX MESSAGE: the log mustn't contain REGEX
check_nolog() {
    if grep -Eq "$2" "$OUT/$1/log.txt"; then
        fail "$1" "$3 (see out/$1/log.txt)"
    else
        pass "$1: $3"
    fi
}

# check_cfg NAME FILE REGEX MESSAGE: out/NAME/FILE must have a line REGEX
check_cfg() {
    if grep -Eq "$3" "$OUT/$1/$2" 2>/dev/null; then
        pass "$1: $4"
    else
        fail "$1" "$4 (not in out/$1/$2)"
    fi
}

# check_text NAME REGEX MESSAGE: the screen's text (the script's "text"
# command, in the log) must have a line REGEX
check_text() {
    if sed -n '/screen:$/,/end of screen/p' "$OUT/$1/log.txt" | grep -Eq "$2"; then
        pass "$1: $3"
    else
        fail "$1" "$3 (see the screen in out/$1/log.txt)"
    fi
}

no_underruns() {
    if grep -q "underruns [1-9]" "$OUT/$1/log.txt"; then
        fail "$1" "audio underrun (see out/$1/log.txt)"
    else
        pass "$1: no audio underruns"
    fi
}

# sound_made NAME: something other than silence reached the output
sound_made() {
    local changes
    changes=$(grep "changing samples" "$OUT/$1/log.txt" | tail -1 | sed 's/.*changing samples \([0-9]*\).*/\1/')
    if [ "${changes:-0}" -gt 0 ]; then
        pass "$1: sound output"
    else
        fail "$1" "no sound reached the output"
    fi
}

# count NAME FILE R G B: how many pixels of that colour (as the RGB565
# frame buffer has it) the screenshot has
count() {
    python3 - "$OUT/$1/$2.ppm" "$3" "$4" "$5" <<'EOF'
import sys
try:
    data = open(sys.argv[1], 'rb').read()
except OSError:
    print(0)
    sys.exit(0)
parts = data.split(b'\n', 3)
px = parts[3]
r, g, b = (int(v) for v in sys.argv[2:5])
want = bytes([(r >> 3) * 255 // 31, (g >> 2) * 255 // 63, (b >> 3) * 255 // 31])
print(sum(1 for i in range(0, len(px), 3) if px[i:i + 3] == want))
EOF
}

# The menu's bar (osd.c's C_BAR, 0x2589).
BAR="32 176 72"

# colour NAME FILE R G B MIN WHAT: at least MIN pixels of that colour
colour() {
    local n
    n=$(count "$1" "$2" $3 $4 $5)
    if [ "$n" -ge "$6" ]; then
        pass "$1: $7 ($2)"
    else
        fail "$1" "$7: only $n pixels in $2.ppm"
    fi
}

same() {
    if [ -f "$OUT/$1/$2.ppm" ] && [ -f "$OUT/$1/$3.ppm" ] && cmp -s "$OUT/$1/$2.ppm" "$OUT/$1/$3.ppm"; then
        pass "$1: $2 and $3 are the same"
    else
        fail "$1" "$2 and $3 differ"
    fi
}
differ() {
    if [ -f "$OUT/$1/$2.ppm" ] && [ -f "$OUT/$1/$3.ppm" ] && ! cmp -s "$OUT/$1/$2.ppm" "$OUT/$1/$3.ppm"; then
        pass "$1: $2 and $3 differ"
    else
        fail "$1" "$2 and $3 should differ"
    fi
}

# USB HID usages used below.
PAUSE=0x48 F12=0x45 DOWN=0x51 UP=0x52 ENTER=0x28 ESC=0x29 POWER=0x66 KP1=0x59 ROW1=0x1e

# KEY USAGE FRAME: press at FRAME, release two frames later
key() { printf '%d key %s 1\\n%d key %s 0\\n' "$2" "$1" $(($2 + 2)) "$1"; }
# HOLD USAGE FROM TO: held from FROM to TO
hold() { printf '%d key %s 1\\n%d key %s 0\\n' "$2" "$1" "$3" "$1"; }
# DOWNS N FRAME: N presses of Down from FRAME, four frames apart
downs() {
    local i
    for ((i = 0; i < $1; i++)); do key $DOWN $(($2 + i * 4)); done
}

# The groups of tests don't depend on each other: they run together, each
# with its output in out/GROUP.txt, and are shown in order.
GROUPS_RUN=
group() {
    GROUPS_RUN="$GROUPS_RUN $1"
    "$1" > "$OUT/$1.txt" 2>&1 &
}

t_no_system() {
echo "No system"
run nosystem 60 "" "100 shot a.ppm\\n101 quit\\n"
check_log nosystem "There is no system in the card's mainframe folder" "it says there is none"
colour nosystem a $BAR 5000 "on the menu's screen"
}

t_a_disk_to_ipl() {
echo "A disk to IPL (make_test_disk.py)"
system ipl
run ipl 60 "" "30 wait TEST DISK\\n+5 audio\\n+1 type Hello, there\\\\n\\n+20 text\\n+1 shot a.ppm\\n+1 devices\\n$(key $PAUSE '+5')+10 quit\\n"
check_log ipl "test\\.cnf, 1 MB" "the system on the card is found"
check_log ipl "IPL from 190" "and IPLed"
check_text ipl "^ *Hello, there" "what is typed gets to the program and back"
check_log ipl "191.*3350.*file not found" "a disk that is missing is reported"
sound_made ipl
run ipl 60 "" "30 wait TEST DISK\\n+5 type stop\\\\n\\n+20 shot b.ppm\\n+1 quit\\n"
check_log ipl "stopped, PSW 00020000 00000ABC" "a wait state is shown"
}

t_sound_at_44_1_and_48() {
echo "Sound at 44.1 and 48 kHz"
for rate in 44100 48000; do
    system sound$rate
    BMMAINFRAME_SIM_RATE=$rate run sound$rate 60 "" "900 type x\\\\n\\n1000 audio\\n1001 quit\\n"
    line=$(grep "audio written" "$OUT/sound$rate/log.txt" | tail -1)
    max=$(echo "$line" | sed 's/.*after write max \([0-9]*\).*/\1/')
    cap=$(grep "sound open" "$OUT/sound$rate/log.txt" | head -1 | sed 's/.*, \([0-9]*\) frames.*/\1/')
    if [ -n "$max" ] && [ -n "$cap" ] && [ "$max" -le $((cap * 90 / 100)) ]; then
        pass "sound$rate: the sound buffer never fills ($max of $cap)"
    else
        fail sound$rate "the sound buffer filled: $line (capacity $cap)"
    fi
    no_underruns sound$rate
done
}

t_menu() {
echo "Menu"
system menu
run menu 60 "" "100 shot before.ppm\\n$(key $PAUSE 110)130 shot menu.ppm\\n$(key $ESC 140)160 shot after.ppm\\n161 quit\\n"
colour menu menu $BAR 5000 "Pause opens the menu"
same menu before after
system padmenu
run padmenu 60 "" '100 pad 0 0\n110 pad 0 0x0100\n114 pad 0 0\n130 shot menu.ppm\n131 quit\n'
colour padmenu menu $BAR 5000 "a gamepad's Home opens the menu"

echo "The mainframe goes on behind the menu"
system behind
run behind 60 "" "30 wait TEST DISK\\n+5 type ab\\\\n\\n$(key $PAUSE '+1')+30 text\\n+1 quit\\n"
check_text behind "^ *ab" "the program answered with the menu open"
}

t_settings_are_saved() {
echo "Settings are saved"
# Menu, Mainframe (two down), IPL at Power On (four down).
system autoipl
run autoipl 60 "" "$(key $PAUSE 100)$(downs 2 110)$(key $ENTER 140)$(downs 4 150)$(key $ENTER 170)200 quit\\n"
check_cfg autoipl bmmainframe.cfg "^autoipl=0" "no IPL at power on, saved to bmmainframe.cfg"
run autoipl 60 "" "100 quit\\n"
check_nolog autoipl "IPL from" "and none the next time"
# Menu, Terminal and Keys (three down), Colours (one down): the next one.
system colours
run colours 60 "" "30 wait TEST DISK\\n+1 shot a.ppm\\n$(key $PAUSE 100)$(downs 3 110)$(key $ENTER 140)$(key $DOWN 150)$(key $ENTER 160)$(key $DOWN 170)$(key $ENTER 180)$(key $PAUSE 190)220 shot b.ppm\\n221 quit\\n"
check_cfg colours bmmainframe.cfg "^palette=1" "Terminal: other colours"
differ colours a b

# A reader on the network: menu, Network (seven down), Jobs over the Network (twelve down).
system cardport
printf '000D 3505 3599 sockdev ascii eof\n' >> "$OUT/cardport/mainframe/test/test.cnf"
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=10000 run cardport 60 "" "$(key $PAUSE 100)$(downs 7 110)$(key $ENTER 160)$(downs 12 170)225 shot menu.ppm\\n$(key $ENTER 230)260 quit\\n"
check_log cardport "card reader 00D takes jobs on port 3599" "a card reader on the network"
check_cfg cardport bmmainframe.cfg "^cardport=0" "Network: no jobs over it"
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=10000 run cardport 60 "" "100 quit\\n"
check_nolog cardport "takes jobs on port" "and its port is closed the next time"

# The console on the network, off at first: Network, thirteen down, and Yes (above No).
check_nolog cardport "the console is on the network" "the console isn't on the network by itself"
system console
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=11000 run console 60 "" "$(key $PAUSE 100)$(downs 7 110)$(key $ENTER 160)$(downs 13 170)$(key $ENTER 240)250 shot ask.ppm\\n$(key $UP 255)$(key $ENTER 265)275 shot menu.ppm\\n290 quit\\n"
check_cfg console bmmainframe.cfg "^console=1" "Network: the console there too, once asked"
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=11000 run console 60 "" "100 quit\\n"
check_log console "the console is on the network, port 3271" "and it is the next time"
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=11000 run console 60 "console_port=3270 tn3270=1 tn3270_port=3270" "100 quit\\n"
check_nolog console "the console is on the network, port" "but not at another's port"

echo "A job from the menu"
# test.cnf's reader takes it; the test's program doesn't read it.
system jobs
echo "//TEST JOB" > "$OUT/jobs/jobs/test.jcl"
run jobs 60 "" "$(key $PAUSE 100)$(key $ENTER 110)125 shot list.ppm\\n$(key $DOWN 130)$(key $ENTER 140)180 quit\\n"
check_log jobs "test\\.jcl" "put in the card reader"
}

t_profiles() {
echo "Profiles"
# From the web UI: a new one, its own settings, and back.
system profiles
# Terminal and Keys (three down), Colours (one down): the next one.
run profiles 60 "autoipl=0" "100 profile create Test system\n105 profile-result\n110 profile rename test-system|My System\n115 profile-result\n$(key $PAUSE 120)$(downs 3 125)$(key $ENTER 140)$(key $DOWN 150)$(key $ENTER 160)$(key $DOWN 170)$(key $ENTER 180)$(key $PAUSE 190)+10 profile list\n+5 profile-result\n+5 profile switch main\n+0 profile switch main\n+10 profile-result\n+10 profile list\n+5 profile-result\n+10 profile delete main\n+5 profile-result\n+5 profile switch nothing\n+5 profile-result\n+5 profile create  bad\n+5 profile-result\n+5 profile switch test-system\n+5 profile-result\n+5 profile delete test-system\n+5 profile-result\n+10 quit\n"
check_log profiles "frame 105 profile result: 200" "a new profile"
check_log profiles "\"running\":\"test-system\".*\"name\":\"Main\".*\"name\":\"My System\",\"machine\":\"The first system on the card\"" "listed, with its new name"
check_cfg profiles profiles/test-system/bmmainframe.cfg "^palette=1" "its settings are its own"
check_log profiles "profile request: busy" "one request at a time"
check_log profiles "profile result: 200" "back to Main"
check_log profiles "\"running\":\"main\"" "Main runs"
if grep -qs "^palette=1" "$OUT/profiles/bmmainframe.cfg"; then
    fail profiles "Main has the other profile's colours"
else
    pass "profiles: Main's settings are in the card's bmmainframe.cfg"
fi
check_log profiles "profile result: 409 Main can't" "Main can't be deleted"
check_log profiles "profile result: 409 There is no such" "no such profile"
check_log profiles "profile result: 200" "switched without a reboot"
check_log profiles "profile result: 409 The running" "the running one can't be deleted"
check_cfg profiles profiles/active.txt "^profile=test-system" "the choice is kept"
run profiles 60 "" "50 quit\n"
check_log profiles "profile My System" "started at the next power-on"
echo "profile=gone" > "$OUT/profiles/profiles/active.txt"
run profiles 60 "" "50 profile delete test-system\n55 profile-result\n60 quit\n"
check_log profiles "Profile gone can't be read: started Main" "one that is gone: Main instead"
check_log profiles "profile result: 200" "deleted"
if [ -e "$OUT/profiles/profiles/test-system" ]; then
    fail profiles "a deleted profile's folder is still there"
else
    pass "profiles: its folder is gone"
fi
# Menu, Profiles (four down): a new one, then Main again
# (first of the list).
system profilemenu
run profilemenu 60 "autoipl=0" "$(key $PAUSE 100)$(downs 4 110)138 shot main.ppm\n$(key $ENTER 140)150 shot profiles.ppm\n$(key $DOWN 152)$(key $ENTER 160)170 type games\n$(key $ENTER 220)$(key $ENTER 235)$(key $UP 245)$(key $ENTER 255)265 shot list.ppm\n$(key $UP 270)$(key $ENTER 280)400 shot after.ppm\n401 quit\n"
check_log profilemenu "new profile games" "Profiles > New from the Settings Now"
check_cfg profilemenu profiles/active.txt "^profile=main" "Profiles > Switch to"
check_log profilemenu "BMMainframe: profile Main" "the machine starts again as it"
}

t_the_clock_and_sync_t() {
echo "The clock and Sync Time Now in the Network menu"
# Menu, Network (seven down), Sync Time Now (eight down).
system clock
system clockoff
BMMAINFRAME_IP=192.0.2.1 run clock 60 "autoipl=0" "$(key $PAUSE 100)$(downs 7 110)$(key $ENTER 160)$(downs 8 170)210 shot unset.ppm\n$(key $ENTER 220)250 shot syncing.ppm\n350 shot set.ppm\n$(key $ENTER 360)390 shot again.ppm\n490 shot done.ppm\n500 quit\n"
check_log clock "clock sync asked for" "Sync Time Now asks for the time"
differ clock unset syncing
differ clock syncing set
differ clock set again
same clock set done
check_nolog clock "reboot requested" "nothing else is chosen"
run clockoff 60 "autoipl=0" "$(key $PAUSE 100)$(downs 7 110)$(key $ENTER 160)$(downs 8 170)$(key $ENTER 210)240 shot off.ppm\n250 quit\n"
check_nolog clockoff "clock sync asked for" "not without a network"
}

t_wi_fi_settings_chang() {
echo "Wi-Fi settings changed in the menu keep the Wi-Fi key"
# Menu, Network (seven down), Wi-Fi Country (four down): GB. wifi NAME PSK WHAT
wifi() {
    system "$1"
    printf 'country=US\n\nnetwork={\n\tssid="Home"\n\tpsk=%s\n\tkey_mgmt=WPA-PSK\n}\n' "$2" > "$OUT/$1/wpa_supplicant.conf"
    run "$1" 60 "autoipl=0" "$(key $PAUSE 100)$(downs 7 110)$(key $ENTER 160)$(downs 4 170)$(key $ENTER 195)$(key 0x2a 200)$(key 0x2a 205)210 type GB\n$(key $ENTER 230)260 quit\n"
    check_cfg "$1" wpa_supplicant.conf "^country=GB" "the country changed"
    if grep -qF "psk=$2" "$OUT/$1/wpa_supplicant.conf"; then
        pass "$1: $3"
    else
        fail "$1" "the key was spoiled (see out/$1/wpa_supplicant.conf)"
    fi
}
# As wpa_passphrase writes it, not in quotes.
wifi wifikey 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef "a key of 64 hex digits kept"
wifi wifiquote '"pass"word1"' "a password with a quote in it kept"
}

t_web_ui_requests() {
echo "Web UI requests"
system reboot
run reboot 60 "" '30 devices\n100 webui reboot\n160 quit\n'
check_log reboot "reboot requested" "reboots"
check_log reboot "190.*2311.*test\.2311" "the devices are listed"
run devices 60 "" '30 devices\n40 quit\n'
check_nolog devices "^.*device .*2311" "and none with no system"
system runcnf
run runcnf 60 "autoipl=0" '100 run ./mainframe/test/test.cnf\n160 quit\n'
check_cfg runcnf bmmainframe.cfg "^system=.*test\.cnf" "a configuration becomes the profile's system"
run notafile 60 "" '100 run ./x.jcl\n160 quit\n'
check_log notafile "mainframe isn't running" "a job with no mainframe"

echo "The power key (Pi 400: Fn+F10) shuts down"
system powerkey
run powerkey 60 "" "$(key $POWER 100)160 quit\\n"
check_log powerkey "Shutting down|power off requested" "the power key"
check_log powerkey "power off requested" "powers off"
}

t_usb_sticks() {
echo "USB sticks"
# The sticks are usb/, usb2/ and usb3/ here; the card's top folder lists
# a folder for each stick plugged in ("USB:"), and a path in it is the
# stick's (src/port/fswrap.c, usbsticks.c).
mkdir -p "$OUT/usbsticks/usb"
echo "//USB JOB" > "$OUT/usbsticks/usb/a.jcl"
BMMAINFRAME_USB=1 run usbsticks 60 "" '100 ls .\n101 stat ./USB:\n102 stat ./USB:/a.jcl\n103 ls ./USB:/\n104 stat ./USB2:\n300 usb 1 0\n360 ls .\n361 stat ./USB:\n400 quit\n'
check_log usbsticks "ls \\.:.* USB:" "the card's top folder lists USB:"
check_log usbsticks "frame 101: stat \\./USB:: dir" "USB: is a folder"
check_log usbsticks "stat \\./USB:/a\\.jcl: file" "and /USB:/a.jcl the stick's file"
check_log usbsticks "ls \\./USB:/: a\\.jcl" "the stick's folder lists its files"
check_log usbsticks "stat \\./USB2:: missing" "no second stick, no USB2:"
check_log usbsticks "frame 361: stat \\./USB:: missing" "the stick pulled out: USB: is gone"

echo "The shortest sound buffer (Pi 4 and 5)"
BMMAINFRAME_SOUND_MIN_MS=40 run soundmin 60 "audio_buffer_ms=20" '100 quit\n'
check_log soundmin "sound buffer 20 ms is too short on this Pi; using 40 ms" "audio_buffer_ms=20 is raised to the board's 40 ms"
}

t_network_terminals() {
echo "Network terminals"
system tn3270
(cd "$OUT/tn3270" && python3 "$HERE/tn3270_test.py" 3279 > client.txt 2>&1) &
BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 run tn3270 60 "tn3270=1 tn3270_port=3279" '200 quit\n'
wait $!
check_log tn3270 "3270 terminals: 127.0.0.1:3279" "the port is open"
}

t_the_updater() {
echo "The updater (tools/update/test/run_tests.py tests more of it)"
# A card with version 0.0.1's files, one of them changed by the user, and a
# zip with version 99.0.0's.
mkdir -p "$OUT/update/jobs" "$OUT/update-new/jobs" "$OUT/update-old"
echo "old kernel" > "$OUT/update/kernel_2712.img"
echo "old readme" > "$OUT/update/README.txt"
echo "disable_overscan=1" > "$OUT/update/config.txt"
: > "$OUT/update/jobs/a.jcl"
: > "$OUT/update-history.txt"
gen() { python3 "$ROOT/tools/update/gen_update_manifest.py" "$@" --history "$OUT/update-history.txt" > /dev/null; }
cp "$OUT/update"/*.img "$OUT/update"/*.txt "$OUT/update-old/"
gen release --stage "$OUT/update-old" --version v0.0.1 --update-history
echo "gpu_mem=64" >> "$OUT/update/config.txt"
echo "new kernel" > "$OUT/update-new/kernel_2712.img"
echo "new readme" > "$OUT/update-new/README.txt"
echo "disable_overscan=0" > "$OUT/update-new/config.txt"
echo "jobs go here" > "$OUT/update-new/jobs/README.txt"
gen package --stage "$OUT/update-new" --version v99.0.0 --out "$OUT/update/bmmainframe-update.zip"
PGDN=0x4e
# Not now (one up from the last row): the machine starts, nothing changes.
run update 60 "" "100 shot list.ppm\n125 profile create No\n130 profile-result\n135 profile list\n140 profile-result\n145 webui capture\n150 capture-result\n$(key $PGDN 160)170 shot end.ppm\n$(key $UP 175)$(key $ENTER 185)400 shot after.ppm\n401 quit\n"
check_log update "update: /bmmainframe-update\.zip found" "a waiting update is found"
check_log update "view 640x480" "its screen"
check_log update "frame 130 profile result: 409" "nor new profiles"
check_log update "frame 140 profile result: 200" "but their list"
check_log update "screen capture result: failed" "nor screen captures"
check_log update "There is no system" "Not Now goes on to start the machine"
if [ -e "$OUT/update/bmmainframe-update.zip" ]; then
    pass "update: the zip stays for next time"
else
    fail update "the zip has gone after Not Now"
fi
check_cfg update kernel_2712.img "^old kernel" "Not Now changes nothing"
# Update now (another one up), and yes.
run update 60 "" "$(key $PGDN 100)$(key $UP 110)$(key $UP 120)$(key $ENTER 130)150 shot sure.ppm\n$(key $ENTER 160)300 shot done.ppm\n$(key $ENTER 310)700 quit\n"
check_log update "[Rr]eboot" "then it reboots"
check_cfg update kernel_2712.img "^new kernel" "the new kernel"
check_cfg update README.txt "^new readme" "and files"
check_cfg update jobs/README.txt "jobs go here" "and a new one"
check_cfg update config.txt "^gpu_mem=64" "a changed file is kept"
check_cfg update backup/kernel/vdev/kernel_2712.img "^old kernel" "the old kernel is backed up"
if [ -e "$OUT/update/bmmainframe-update.zip" ] || [ -e "$OUT/update/update_tmp" ]; then
    fail update "the zip or update_tmp is still there"
else
    pass "update: the zip and its working files are gone"
fi
}

t_tapes() {
echo "Tapes"
mkdir -p "$OUT/tapefile"
if "$HERE/build/diskcache_test" > "$OUT/diskcache.txt" 2>&1; then
    pass "the disks' tracks in memory are the ones on the disks"
else
    fail diskcache "wrong (see out/diskcache.txt)"
fi
if "$HERE/build/tcpip_test" > "$OUT/tcpip.txt" 2>&1; then
    pass "TCP/IP for programs, alone"
else
    fail tcpip "TCP/IP for programs, alone (see out/tcpip.txt)"
fi
if "$HERE/build/netconsole_test" > "$OUT/netconsole.txt" 2>&1; then
    pass "the console on the network, everyone typing at once"
else
    fail netconsole "the console on the network (see out/netconsole.txt)"
fi
if "$HERE/build/scom_test" > "$OUT/scom.txt" 2>&1; then
    pass "a screen that ends anywhere is sent to a network terminal in whole orders"
else
    fail scom "$(tail -1 "$OUT/scom.txt") (see out/scom.txt)"
fi
if "$HERE/build/cckd_test" > "$OUT/cckd.txt" 2>&1; then
    pass "compressed disks: read, written, and whole when switched off at any moment"
else
    fail cckd "$(tail -1 "$OUT/cckd.txt")"
fi
if "$HERE/build/tapefile_test" "$OUT/tapefile" > "$OUT/tapefile/log.txt" 2>&1; then
    pass "tapefile: writing .aws and .het, reading both ways"
else
    fail tapefile "$(head -1 "$OUT/tapefile/log.txt")"
fi
# Compressed with bzip2, as Hercules can. It is read like the tape it is from.
"$HERE/build/tapefile_test" -m "$OUT/tapefile/plain.aws" PLAIN1
python3 "$HERE/bzip2_tape.py" "$OUT/tapefile/bz.het" "$OUT/tapefile/plain.aws"
python3 "$HERE/bzip2_tape.py" "$OUT/tapefile/cards.het" CARDS1 "SOME CARDS"
"$HERE/build/tapefile_test" -d "$OUT/tapefile/plain.aws" > "$OUT/tapefile/plain.txt"
if "$HERE/build/tapefile_test" -d "$OUT/tapefile/bz.het" | cmp -s - "$OUT/tapefile/plain.txt" \
    && "$HERE/build/tapefile_test" -d "$OUT/tapefile/cards.het" | grep -q "^8000 " \
    && [ "$("$HERE/build/tapefile_test" -v "$OUT/tapefile/cards.het")" = CARDS1 ]; then
    pass "tapefile: reading tapes compressed with bzip2"
else
    fail tapefile "a tape compressed with bzip2 can't be read"
fi
# The web UI puts one on the drive; the menu (Tape Drives, one down; with one
# drive that is its menu) makes a new one there, and takes it off.
system tapes
sed -i.old '/3420/d' "$OUT/tapes/mainframe/test/test.cnf"
printf '0180 3420 tapes/gone.het\n' >> "$OUT/tapes/mainframe/test/test.cnf"
"$HERE/build/tapefile_test" -m "$OUT/tapes/mine.aws" MINE01
echo "no tape" > "$OUT/tapes/bad.het"
run tapes 60 "" "30 wait TEST DISK\n+5 run ./mine.aws\n+5 devices\n+5 run ./bad.het\n+5 tape 180 -\n+5 run ./bad.het\n$(key $PAUSE 100)$(key $DOWN 110)$(key $ENTER 120)135 shot empty.ppm\n$(key $DOWN 140)$(key $ENTER 150)160 type BMMF01\n$(key $ENTER 220)250 shot new.ppm\n251 devices\n$(downs 2 255)$(key $ENTER 270)$(key $ENTER 285)310 devices\n315 quit\n"
check_log tapes "180 has no tape.*file not found" "a tape that is missing leaves an empty drive"
check_log tapes "On tape drive 180: mine\.aws \(read only\)" "the web UI mounts a tape, without a write ring"
check_log tapes "bad\.het: there is no empty tape drive" "one tape for a drive"
check_log tapes "bad\.het: not a tape" "not a file that isn't a tape"
check_log tapes "On tape drive 180: BMMF01\.het \(can be written\)" "the menu makes a new tape"
check_log tapes "tape drive 180 unloaded" "and takes it off"
if [ "$("$HERE/build/tapefile_test" -v "$OUT/tapes/tapes/BMMF01.het")" = BMMF01 ]; then
    pass "tapes: it has its label"
else
    fail tapes "the new tape has no label"
fi
}

t_typewriter() {
echo "The typewriter, a card reader and a blank disk (make_test_cards.py)"
mkdir -p "$OUT/typewriter"
python3 "$HERE/make_test_cards.py" "$OUT/typewriter/mainframe/cards"
# Down to Mainframe, and there to Devices, the third of which is the disk.
run typewriter 60 "ipl=00C" "30 wait TYPE SOMETHING\n$(key $PAUSE 60)$(downs 2 80)$(key $ENTER 100)$(downs 6 120)$(key $ENTER 160)$(downs 2 180)200 shot devices.ppm\n$(key $ENTER 210)$(key $UP 225)$(key $ENTER 240)260 type test01\n$(key $ENTER 320)480 shot made.ppm\n890 shot done.ppm\n$(key $ENTER 900)920 devices\n$(key $ESC 930)$(key $ESC 950)$(key $ESC 970)$(key $ESC 990)1020 type Hello typewriter\\\\n\n+90 wait YOU TYPED Hello typewriter\n+5 text\n+1 shot typed.ppm\n+5 quit\n"
check_log typewriter "00C.*1442.*ipl.cards" "a 1442 has the cards of the configuration"
check_log typewriter "YOU TYPED Hello typewriter" "a program from it writes on the typewriter and reads"
check_log typewriter "stopped, PSW 00020000 0000ABCD" "and ends"
check_log typewriter "device 150 2314 new\.2314$" "a blank disk is online while the program runs"
# As Hercules's dasdinit made it, but for the serial number of the drive and the owner.
if [ "$(python3 -c 'import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' \
        "$OUT/typewriter/mainframe/cards/dasd/new.2314" 2>/dev/null)" = \
     8a2ef55244973a08ca052f97267f0eaa8d27d1e833258b2f5caf76d936ae45ca ]; then
    pass "typewriter: the blank disk is right"
else
    fail typewriter "the blank disk is wrong or missing"
fi
}

t_configurations() {
echo "Hercules's way of writing configurations"
system config
mkdir -p "$OUT/config/mainframe/test/conf"
mv "$OUT/config/mainframe/test/test.cnf" "$OUT/config/mainframe/test/conf/test.cnf"
printf 'INCLUDE conf/${MORE:=another}.cnf\n000C 3505 3505 sockdev ascii trunc eof\n0388 ${KIND:=3390} dasd/none.3390\n' >> "$OUT/config/mainframe/test/conf/test.cnf"
printf '0380 3380 dasd/none.3380\n000F 1403 prt/new.txt\n' > "$OUT/config/mainframe/test/conf/another.cnf"
run config 60 "" "30 wait TEST DISK\\n+5 devices\\n+5 quit\\n"
check_log config "conf/test\\.cnf, 1 MB" "the system's file is found, not one that it includes"
check_log config "380.*3380.*file not found" "INCLUDE, and a 3380"
check_log config "388.*3390.*file not found" "variables, and a 3390"
if [ -e "$OUT/config/mainframe/test/prt/new.txt" ]; then
    pass "config: a printer's folder is made"
else
    fail config "a printer's folder isn't made"
fi
run config 60 "system=test" "30 wait TEST DISK\\n+5 quit\\n"
check_log config "conf/test\\.cnf, 1 MB" "system= with the folder's name"
}

# tape_job NAME: tape.jcl ran there, and its tape is right
tape_job() {
    if grep -aqs "HELLO FROM A TAPE" "$OUT/$1"/discard/prt*; then
        pass "$1: a file read back from a tape"
    else
        fail "$1" "what was written on a tape isn't printed"
    fi
    if "$HERE/build/tapefile_test" -d "$OUT/$1/tape.het" > "$OUT/$1/tape.txt" \
        && [ "$(grep -c mark "$OUT/$1/tape.txt")" -ge 6 ]; then
        pass "$1: the tape has two files, with their labels"
    else
        fail "$1" "the tape is wrong (out/$1/tape.txt)"
    fi
}

for t in t_no_system t_a_disk_to_ipl t_typewriter t_configurations t_tapes t_sound_at_44_1_and_48 t_menu t_settings_are_saved t_profiles t_the_clock_and_sync_t t_wi_fi_settings_chang t_web_ui_requests t_usb_sticks t_network_terminals t_the_updater; do
    group $t
done
wait

if [ -n "${BMMAINFRAME_TK5:-}" ]; then
    mkdir -p "$OUT/tk5/mainframe" "$OUT/tk5/jobs" "$OUT/tk5/discard"
    ln -sfn "$(cd "$BMMAINFRAME_TK5" && pwd)" "$OUT/tk5/mainframe/tk5"
    cp "$HERE/tk5.jcl" "$OUT/tk5/jobs/"
    # The tape job, by a user who may use TK5.
    sed 's|^//BMMFTAPE JOB .*|//BMMFTAPE JOB (1),TEST,CLASS=A,MSGCLASS=A,USER=HERC01,\
// PASSWORD=CUL8TR|' "$HERE/tape.jcl" > "$OUT/tk5/jobs/tape.jcl"
    # A job that mounts its own tape, from the card's folder of tapes.
    mkdir -p "$OUT/tk5/tapes"
    python3 "$HERE/bzip2_tape.py" "$OUT/tk5/tapes/BZTAPE.HET" BZTAPE "FROM A TAPE THE JOB MOUNTED"
    cp "$HERE/tapecmd.jcl" "$OUT/tk5/jobs/"
    # It is shut down as the menu does it.
    BMMAINFRAME_DISCARD=$OUT/tk5/discard BMMAINFRAME_SIM_DATE=1798277777 run tk5 60 "tn3270=0" "0 wait IEA101A\\n+5 type \\\\n\\n+3700 run ./jobs/tk5.jcl\\n+5 tape 480 tape.het 1 BMMF01\\n+200 run ./jobs/tape.jcl\\n+1500 run ./jobs/tapecmd.jcl\\n+845 shutdown\\n+3400 text\\n+3400 text\\n+3400 text\\n+1 quit\\n" &
    TK5=$!
    # Again, with its web and FTP servers used over the network, 20000 above
    # their ports (8080, 2121, 22000), and then shut down.
    mkdir -p "$OUT/tk5net/mainframe" "$OUT/tk5net/discard"
    ln -sfn "$(cd "$BMMAINFRAME_TK5" && pwd)" "$OUT/tk5net/mainframe/tk5"
    BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=20000 \
        BMMAINFRAME_DISCARD=$OUT/tk5net/discard BMMAINFRAME_SIM_DATE=1798277777 run tk5net 60 "tn3270=1 tn3270_port=3276" "0 wait IEA101A\\n+5 type \\\\n\\n+5 waitfile net-done\\n+5 shutdown\\n+3400 text\\n+3400 text\\n+3400 text\\n+1 quit\\n" &
    TK5NET=$!
    {
        python3 "$HERE/tk5_net_test.py" 20000 > "$OUT/tk5net.txt" 2>&1
        touch "$OUT/tk5net/net-done"
    } &
    # And its card reader on the network (3505), 10000 above, with a job that
    # gives Hercules commands.
    mkdir -p "$OUT/tk5card/mainframe" "$OUT/tk5card/discard" "$OUT/tk5card/jobs"
    ln -sfn "$(cd "$BMMAINFRAME_TK5" && pwd)" "$OUT/tk5card/mainframe/tk5"
    cp "$HERE/cardcmd.jcl" "$HERE/devlist.jcl" "$OUT/tk5card/jobs/"
    BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=10000 \
        BMMAINFRAME_DISCARD=$OUT/tk5card/discard BMMAINFRAME_SIM_DATE=1798277777 run tk5card 60 "" "0 wait IEA101A\\n+5 type \\\\n\\n+5 waitfile cards-done\\n+1 text\\n+1 quit\\n" &
    TK5CARD=$!
    {
        python3 "$HERE/card_port_test.py" 13505 "$OUT/tk5card/jobs" "$OUT/tk5card/discard/hardcopy.log" > "$OUT/tk5card.txt" 2>&1
        touch "$OUT/tk5card/cards-done"
    } &
fi
for t in $GROUPS_RUN; do
    cat "$OUT/$t.txt"
    FAILED=$((FAILED + $(grep -c "^FAIL" "$OUT/$t.txt")))
done

if [ -n "${BMMAINFRAME_SYSTEM:-}" ]; then
    echo "MVS 3.8j ($BMMAINFRAME_SYSTEM)"
    user=${BMMAINFRAME_USER:-hmvs01}
    boot="0 wait IEA101A\\n+5 type \\\\n\\n+5 wait IFB010D\\n+5 type r 0,u\\\\n\\n+5 wait HASP426\\n+5 type r 1,noreq\\\\n\\n+5 wait HASP099\\n"
    # mvs NAME CMDLINE SCRIPT: with the disks unchanged
    mvs() {
        mkdir -p "$OUT/$1/mainframe" "$OUT/$1/jobs" "$OUT/$1/discard"
        ln -sfn "$(cd "$BMMAINFRAME_SYSTEM" && pwd)" "$OUT/$1/mainframe/mvs"
        cp "$HERE/test.jcl" "$HERE/tape.jcl" "$OUT/$1/jobs/"
        # A long listing with skips to new pages: JES2 prints it in chains
        # whose first command can be a skip.
        {
            printf '%s\n' "//BMMFPAGE JOB (1),'BMMAINFRAME',CLASS=A,MSGCLASS=A" \
                "//PRINT   EXEC PGM=IEBPTPCH" "//SYSPRINT DD SYSOUT=*" \
                "//SYSUT2   DD SYSOUT=*" "//SYSIN    DD *" " PRINT MAXFLDS=1" \
                " RECORD FIELD=(80)" "/*" "//SYSUT1   DD *"
            seq -f "PAGED LINE %05g" 1 1200
            printf '%s\n' "/*" "//"
        } > "$OUT/$1/jobs/paged.jcl"
        BMMAINFRAME_DISCARD=$OUT/$1/discard BMMAINFRAME_SIM_DATE=1798277777 run "$1" 60 "$2" "$3"
    }
    mvs mvsjob "tn3270=0" "${boot}+5 run ./jobs/test.jcl\\n+5 wait HASP395 BMMFTEST\\n+400 text\\n+5 run ./jobs/paged.jcl\\n+5 wait HASP250 BMMFPAGE\\n+5 quit\\n" &
    # Tapes, the 3211 (this system's second printer), and shutting down from
    # the menu, which ends with the Pi off.
    mvs mvstape "tn3270=0" "${boot}+5 tape 100 tape.het 1 BMMF01\\n+60 type \$p prt1\\\\n\\n+60 type \$t prt2,q=a\\\\n\\n+60 run ./jobs/tape.jcl\\n+5 wait HASP395 BMMFTAPE\\n+300 shutdown off\\n+3000 text\\n+1 quit\\n" &
    # In a time zone 8 hours behind UTC, as timezone=-480 sets it.
    TZ=UTC+8:00 mvs mvstso "tn3270=0" "${boot}+5 type s net\\\\n\\n+5 wait IST020I\\n+30 key 0xe0 1\\n+1 key 0x3b 1\\n+1 key 0x3b 0\\n+1 key 0xe0 0\\n+5 wait Logon\\n+5 type logon $user\\\\n\\n+5 wait READY\\n+5 type time\\\\n\\n+120 text\\n+5 type logoff\\\\n\\n+300 text\\n+1 quit\\n" &
    # A terminal on the network logs on. (403, the first that isn't on the
    # screen, is inactive in this MVS until the operator activates it.)
    BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 mvs mvsnet "tn3270=1 tn3270_port=3278" "${boot}+5 type s net\\\\n\\n+5 wait IST020I\\n+60 type v net,act,id=cuu403\\\\n\\n+1500 text\\n+1 quit\\n" &
    python3 "$HERE/tn3270_test.py" 3278 Logon "=logon $user" READY =time READY =logoff Logon > "$OUT/tn3270-mvs.txt" 2>&1 &
    client=$!
    # The operator activates it before anyone connects; a session whose
    # connection is lost isn't given to the next one, and can be taken up again.
    BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 mvs mvslate "tn3270=1 tn3270_port=3277" "${boot}+5 type s net\\\\n\\n+5 wait TCAS IS INIT\\n+60 type v net,act,id=cuu403\\\\n\\n+300 ls SYSTEM-IS-UP\\n+2700 text\\n+1 quit\\n" &
    # The console from the network, by real 3270 programs.
    if command -v s3270 > /dev/null; then
        BMMAINFRAME_SIM_NET=1 BMMAINFRAME_IP=127.0.0.1 BMMAINFRAME_PORT_OFFSET=10000 mvs mvscons "console=1" "0 waitfile console-done\\n+60 text\\n+1 quit\\n" &
        python3 "$HERE/console_test.py" 13271 "$OUT/mvscons" > "$OUT/console-mvs.txt" 2>&1 &
    fi
    (
        for i in $(seq 500); do
            grep -qs "SYSTEM-IS-UP" "$OUT/mvslate/log.txt" && break
            sleep 0.1
        done
        python3 "$HERE/tn3270_test.py" 3277 @enter Logon "=logon $user" READY &&
        # TSO can leave a session hanging that is taken up again before MVS has
        # noticed that its terminal is gone.
        sleep 3 &&
        python3 "$HERE/tn3270_test.py" 3277 @enter Logon "=logon $user reconnect" SUCCESSFUL = READY =time READY =logoff Logon
    ) > "$OUT/tn3270-late.txt" 2>&1 &
    late=$!
    if wait $late; then
        pass "mvslate: connecting once the system is up, and again after a lost connection"
    else
        fail mvslate "connecting once the system is up (see out/tn3270-late.txt)"
    fi
    if wait $client; then
        pass "mvsnet: TSO over the network"
    else
        fail mvsnet "TSO over the network (see out/tn3270-mvs.txt)"
    fi
    wait
    if ! command -v s3270 > /dev/null; then
        echo "(Install x3270's s3270 to test the console on the network with it.)"
    elif grep -q "^done, 0 wrong" "$OUT/console-mvs.txt"; then
        pass "mvscons: MVS started and used from two network consoles ($(grep -c '^ok' "$OUT/console-mvs.txt") checks)"
    else
        fail mvscons "MVS from the network's consoles (see out/console-mvs.txt)"
    fi
    check_log mvsjob "HASP395 BMMFTEST ENDED" "a job runs"
    if grep -rqs "HELLO FROM BMMAINFRAME" "$OUT/mvsjob/discard"; then
        pass "mvsjob: and prints"
    else
        fail mvsjob "its output isn't on a printer (out/mvsjob/discard)"
    fi
    if [ "$(grep -aho "PAGED LINE [0-9]*" "$OUT"/mvsjob/discard/prt* | cksum)" = "$(seq -f "PAGED LINE %05g" 1 1200 | cksum)" ]; then
        pass "mvsjob: a long listing has every line once, in order"
    else
        fail mvsjob "lines of a long listing are missing or repeated (out/mvsjob/discard)"
    fi
    tape_job mvstape
    check_log mvstape "Off tape drive 100" "the system unloads the tape"
    if grep -aqs "HELLO FROM A TAPE" "$OUT/mvstape/discard/prt00f.txt"; then
        pass "mvstape: printed on the 3211"
    else
        fail mvstape "the 3211 doesn't print"
    fi
    check_log mvstape "the system is shut down" "shutting down"
    check_log mvstape "power off requested" "and then the Pi"
    check_log mvstso "READY" "TSO from the screen"
    # 9:36 in UTC, 1:36 there, and this system takes off 5 hours of its own.
    check_log mvstso "TIME-08:3.*PM.*DECEMBER 25" "and its commands, and the time is local time"
else
    echo "(Set BMMAINFRAME_SYSTEM to a folder with MVS 3.8j to test it too.)"
fi

if [ -n "${BMMAINFRAME_TK5:-}" ]; then
    echo "TK5 ($BMMAINFRAME_TK5)"
    wait $TK5 2>/dev/null     # or it has been waited for already
    for step in "GEN .*RC= 0000" "ASM .*RC= 0000" "IDC .*RC= 0000" "HERC .*RC= 0000" "FTPD  *IS PURGED" "READER1  IS DRAINED"; do
        if grep -aEq "$step" "$OUT/tk5/discard/hardcopy.log"; then
            pass "tk5: $step"
        else
            fail tk5 "$step (not in out/tk5/discard/hardcopy.log)"
        fi
    done
    if grep -aqs "HELLO FROM BMMAINFRAME" "$OUT"/tk5/discard/prt*; then
        pass "tk5: the job prints"
    else
        fail tk5 "the job doesn't print"
    fi
    tape_job tk5
    for step in ONE TWO THREE FOUR; do
        if grep -aEq "BMMFTAPE +$step .*RC= 0000" "$OUT/tk5/discard/hardcopy.log"; then
            pass "tk5: tape step $step"
        else
            fail tk5 "tape step $step"
        fi
    done
    # But for "read device characteristics", which IEBCOPY does without.
    if grep -a "IEA000I [0-9A-F]*,CMD" "$OUT/tk5/discard/hardcopy.log" | grep -vq "CMD,64"; then
        fail tk5 "a disk command is refused (out/tk5/discard/hardcopy.log)"
    else
        pass "tk5: no disk command is refused"
    fi
    check_log tk5 "HHC02279I 0:0390 3390 dasd/tk5res" "a command for Hercules"
    check_log tk5 "A job put on tape drive 480: BZTAPE.HET" "a job mounts its tape"
    if [ "$(cat "$OUT"/tk5/discard/prt* | grep -ac "FROM A TAPE THE JOB MOUNTED")" -eq 100 ]; then
        pass "tk5: and reads it, compressed with bzip2"
    else
        fail tk5 "the job doesn't read the tape it mounted"
    fi
    check_log tk5 "secret.aws: not in the system's folder" "but no file outside of the system's folder"
    check_log tk5 "stopped, PSW 000A0000 00000CCC" "shutting down"
    wait $TK5NET 2>/dev/null
    if grep -q "^done, 0 wrong" "$OUT/tk5net.txt"; then
        pass "tk5net: its web and FTP servers ($(grep -c '^ok' "$OUT/tk5net.txt") checks)"
    else
        fail tk5net "its web and FTP servers (see out/tk5net.txt)"
    fi
    for step in "FTPD  *IS PURGED" "HTTPD  *IS PURGED"; do
        if grep -aEq "$step" "$OUT/tk5net/discard/hardcopy.log"; then
            pass "tk5net: $step"
        else
            fail tk5net "$step (not in out/tk5net/discard/hardcopy.log)"
        fi
    done
    check_log tk5net "stopped, PSW 000A0000 00000CCC" "shutting down"
    wait $TK5CARD 2>/dev/null
    if grep -q "^done, 0 wrong" "$OUT/tk5card.txt"; then
        pass "tk5card: jobs over the network ($(grep -c '^ok' "$OUT/tk5card.txt") checks)"
    else
        fail tk5card "jobs over the network (see out/tk5card.txt)"
    fi
    # in_file FILE COUNT TEXT MESSAGE: COUNT lines of it, in what is printed
    in_file() {
        if [ "$(cat "$OUT"/tk5card/discard/$1 2>/dev/null | grep -ac "$3")" -eq "$2" ]; then
            pass "tk5card: $4"
        else
            fail tk5card "$4 (not $2 of '$3' in out/tk5card/discard/$1)"
        fi
    }
    # (The printer may be set to the other file in the middle of it.)
    in_file "*.*" 20000 "LONG JOB LINE" "a long one is whole"
    in_file "*.*" 0 "HALF A JOB\|THIS IS CUT OFF" "nothing of half a job, and cards have 80 columns"
    in_file "*.*" 1 "FROM A DECK THAT A JOB PUT IN" "a job puts a deck in the reader"
    in_file "*.*" 1 "FROM A DECK IN EBCDIC" "a deck in EBCDIC"
    in_file "SECOND.PCH" 1 "PUNCHED CARD" "a job sets the punch to another file"
    in_file "SECOND.TXT" 1 "HHC02279I 0:0390 3390 dasd/tk5res.390 open" "a job sets the printer to another file, and a program gets the list of devices"
    in_file "SECOND.TXT" 2 "HHC02279I 0:000C 3505 3505 sockdev ascii" "and that of the card readers"
    check_log tk5card "HHC02200E 999: no such device" "no such device"
    check_log tk5card "00C, ../DECK.JCL: not in the system's folder" "no deck from outside of the system's folder"
    check_log tk5card "00E, ../OUT.TXT: not in the system's folder" "nor a printer's file"
    check_log tk5card "00E, CONF/TK5.CNF: not a name for what is printed" "nor one of the system's files"
    check_log tk5card "00E, PRT/PRT00F.TXT: another device has that file" "nor another printer's"
    check_log tk5card "Hercules, not done: DEVINIT 390" "and no other disk"
fi

echo
if [ $FAILED -eq 0 ]; then
    echo "All tests passed."
else
    echo "$FAILED test(s) failed."
fi
exit $((FAILED > 0))
