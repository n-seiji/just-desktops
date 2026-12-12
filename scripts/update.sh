#!/bin/sh
# The update steps the app cannot do in-process. Shipped as Contents/Resources/update.sh and run by the app.
#   update.sh verify <zip> <expected-version> <current-version> <team-id> <workdir>
#   update.sh swap <new-app> <app-path> <pid>
# verify exits 0 when <zip> holds a Developer ID signed, notarized just-desktops of the expected version
# that is newer than the running one, and prints one reason on stderr otherwise: 2 bad usage, 11 the
# download could not be unpacked, 12 signature, 13 notarization, 14 version.
# Everything is in functions and main is the last line, so sh has read all of it before the bundle
# this file lives in is moved.
set -eu

BUNDLE_ID="dev.n-seiji.just-desktops"
RELEASES_URL="https://github.com/n-seiji/just-desktops/releases/latest"

usage() {
  echo "usage: update.sh verify <zip> <expected-version> <current-version> <team-id> <workdir>" >&2
  echo "       update.sh swap <new-app> <app-path> <pid>" >&2
  exit 2
}

valid_version() {
  printf '%s\n' "$1" | /usr/bin/grep -Eq '^[0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6}$'
}

# newer <a> <b>: succeeds when a is strictly newer than b (both validated)
newer() {
  old_ifs=$IFS
  IFS=.
  # shellcheck disable=SC2086
  set -- $1 $2
  IFS=$old_ifs
  [ "$1" -ne "$4" ] && { [ "$1" -gt "$4" ]; return; }
  [ "$2" -ne "$5" ] && { [ "$2" -gt "$5" ]; return; }
  [ "$3" -gt "$6" ]
}

fail() {
  code=$1
  shift
  echo "update.sh: $*" >&2
  exit "$code"
}

verify() {
  [ $# -eq 5 ] || usage
  zip=$1 expected=$2 current=$3 team=$4 workdir=$5
  printf '%s\n' "$team" | /usr/bin/grep -Eq '^[A-Z0-9]{10}$' || usage
  valid_version "$expected" || usage
  [ -f "$zip" ] && [ -d "$workdir" ] || usage

  app="$workdir/new/just-desktops.app"
  /usr/bin/ditto -x -k "$zip" "$workdir/new" 2>/dev/null && [ -d "$app" ] && [ ! -L "$app" ] ||
    fail 11 "the zip could not be extracted to $workdir/new/just-desktops.app"
  [ "$(/bin/ls -A "$workdir/new")" = "just-desktops.app" ] || fail 11 "the zip holds more than just-desktops.app"

  req="identifier \"$BUNDLE_ID\" and anchor apple generic and certificate 1[field.1.2.840.113635.100.6.2.6] exists and certificate leaf[field.1.2.840.113635.100.6.1.13] exists and certificate leaf[subject.OU] = \"$team\""
  /usr/bin/codesign --verify --deep --strict -R="$req" "$app" 2>/dev/null ||
    fail 12 "the signature does not satisfy the Developer ID requirement for team $team"

  /usr/sbin/spctl --assess --type execute "$app" 2>/dev/null ||
    fail 13 "Gatekeeper does not accept the app as notarized"

  found=$(/usr/bin/plutil -extract CFBundleShortVersionString raw -o - "$app/Contents/Info.plist" 2>/dev/null) ||
    fail 14 "the app has no version"
  [ "$found" = "$expected" ] || fail 14 "the app is version $found, not $expected"
  valid_version "$found" || fail 14 "the app's version $found is not X.Y.Z"
  valid_version "$current" || fail 14 "the running version $current is not X.Y.Z"
  newer "$found" "$current" || fail 14 "version $found is not newer than $current"
}

# The old app is in place (or was never moved): say so, show the releases page, start what is there, clean up.
abandon() {
  echo "update.sh: $3" >&2
  /usr/bin/open "$RELEASES_URL" || true
  if [ -d "$2" ]; then /usr/bin/open "$2" || true; fi
  /bin/rm -rf "$1"
  exit 1
}

# The old app could not be put back: the work directory holds it, so it stays.
keep() {
  echo "update.sh: $*" >&2
  /usr/bin/open "$RELEASES_URL" || true
  exit 1
}

# Moves the old app aside, puts the new one in its place, starts it, and removes the work directory.
# Opening the releases page on failure is the only sign of it, since nothing is watching this process.
swap() {
  [ $# -eq 3 ] || usage
  new=$1 target=$2 pid=$3
  case "$pid" in '' | *[!0-9]*) usage ;; esac
  newdir=$(/usr/bin/dirname "$new")
  workdir=$(/usr/bin/dirname "$newdir")
  case "$new" in /*/new/just-desktops.app) ;; *) usage ;; esac
  case "$target" in /*.app) ;; *) usage ;; esac
  case "$workdir" in '' | / | .) usage ;; esac
  [ -d "$new" ] || usage

  while kill -0 "$pid" 2>/dev/null; do /bin/sleep 0.1; done

  aside="$workdir/previous.app" # not in new/, whose contents the zip decides
  /bin/mv "$target" "$aside" || abandon "$workdir" "$target" "could not move $target aside"
  # mv into a directory that appeared at the target would report success
  if [ -e "$target" ] || ! /bin/mv "$new" "$target"; then
    /bin/rm -rf "$target"
    /bin/mv "$aside" "$target" || keep "could not put the old app back; it is in $aside"
    abandon "$workdir" "$target" "could not move the new app to $target"
  fi
  /usr/bin/open "$target" || /usr/bin/open "$RELEASES_URL"
  /bin/rm -rf "$workdir"
}

main() {
  [ $# -ge 1 ] || usage
  cmd=$1
  shift
  case "$cmd" in
    verify) verify "$@" ;;
    swap) swap "$@" ;;
    *) usage ;;
  esac
}

main "$@"
