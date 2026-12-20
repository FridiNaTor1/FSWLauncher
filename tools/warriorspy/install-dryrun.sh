#!/bin/sh
# SPDX-License-Identifier: MIT
# Dry run of install.sh without root or systemd: install, a broken update
# (must roll back by itself), a good update and --rollback, all under a
# scratch folder with a stand-in systemctl that runs server.py directly.
#
#   unshare -rn sh install-dryrun.sh <empty scratch folder>
set -u
T=$(mkdir -p "$1" && cd "$1" && pwd)
SRC=$(cd "$(dirname "$0")" && pwd)
ip link set lo up
cat > "$T/systemctl" <<EOS
#!/bin/sh
case "\$1" in
restart)
  [ -f "$T/pid" ] && kill \$(cat "$T/pid") 2>/dev/null && sleep 0.5
  mkdir -p "$T/data" "$T/logs"
  (cd "$T/data" && exec python3 -B "$T/opt/current/server.py" "$T/etc/server.ini" >/dev/null 2>>"$T/server.err") &
  echo \$! > "$T/pid" ;;
esac
exit 0
EOS
chmod +x "$T/systemctl"
export WARRIORSPY_PREFIX="$T/opt" WARRIORSPY_CONFIG="$T/etc/server.ini" WARRIORSPY_UNITS="$T/units"
export WARRIORSPY_DATA="$T/data" WARRIORSPY_LOGS="$T/logs" SYSTEMCTL="$T/systemctl"
mkdir -p "$T/units" "$T/data" "$T/logs"
echo "== first install"; sh "$SRC/install.sh"; echo "rc=$?"
ls "$T/opt/releases"; readlink "$T/opt/current"; cat "$T/etc/server.ini" | head -6
sleep 1.1
echo "== update with a broken server.py (expect rollback)"
mkdir -p "$T/broken"; cp -r "$SRC"/* "$T/broken/"; echo "syntax error here" >> "$T/broken/server.py"
sh "$T/broken/install.sh"; echo "rc=$?"
ls "$T/opt/releases"; readlink "$T/opt/current"
python3 -B "$T/opt/current/healthcheck.py" 127.0.0.1 --quiet --web http://127.0.0.1:8090/ && echo "healthy after rollback"
sleep 1.1
echo "== good update"; sh "$SRC/install.sh"; echo "rc=$?"; ls "$T/opt/releases"; readlink "$T/opt/current"
echo "== manual rollback"; sh "$SRC/install.sh" --rollback; echo "rc=$?"; ls "$T/opt/releases"; readlink "$T/opt/current"
ls "$T/units"; ls "$T/logs"; grep -c "listening on" "$T/logs/server.log"
kill $(cat "$T/pid") 2>/dev/null
