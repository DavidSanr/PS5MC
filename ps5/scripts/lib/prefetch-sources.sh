#!/usr/bin/env bash
# Put the source archives Kodi's build downloads from mirrors.kodi.tv into its
# download directory, taken from the projects' own release pages, so the build
# does not depend on that mirror. The checksums are Kodi's own; an archive that
# cannot be fetched here is left to Kodi's build.
#   usage: prefetch-sources.sh <kodi source> <kodi build dir>
set -uo pipefail
DEPENDS="$1/tools/depends"
DEST="$2/build/download"
GH=https://github.com
VLC=https://download.videolan.org/pub/videolan
mkdir -p "$DEST"

fetch() { # <dir under tools/depends> <url, with VERSION as placeholder>
  local file name version archive hash
  file="$(echo "$DEPENDS/$1"/*-VERSION)"
  name="$(sed -n 's/^LIBNAME=//p' "$file")"
  version="$(sed -n 's/^VERSION=//p' "$file")"
  hash="$(sed -n 's/^SHA512=//p' "$file")"
  archive="$(sed -n 's/^ARCHIVE=//p' "$file")"
  archive="${archive//\$(LIBNAME)/$name}"
  archive="${archive//\$(VERSION)/$version}"
  if curl -fsSL --retry 3 --max-time 120 -o "$DEST/$archive" "${2//VERSION/$version}" &&
     echo "$hash  $DEST/$archive" | sha512sum -c --status; then
    echo "    $archive"
  else
    rm -f "$DEST/$archive"
    echo "    $archive: not available upstream, left to Kodi's mirror"
  fi
}

echo "==> source archives"
fetch native/swig "https://downloads.sourceforge.net/project/swig/swig/swig-VERSION/swig-VERSION.tar.gz" &
fetch target/crossguid "$GH/graeme-hill/crossguid/archive/VERSION.tar.gz" &
fetch target/exiv2 "$GH/Exiv2/exiv2/archive/refs/tags/vVERSION.tar.gz" &
fetch target/flatbuffers "$GH/google/flatbuffers/archive/refs/tags/vVERSION.tar.gz" &
fetch target/fmt "$GH/fmtlib/fmt/archive/refs/tags/VERSION.tar.gz" &
fetch target/nlohmann_json "$GH/nlohmann/json/releases/download/vVERSION/json.tar.xz" &
fetch target/pcre2 "$GH/PCRE2Project/pcre2/releases/download/pcre2-VERSION/pcre2-VERSION.tar.bz2" &
fetch target/spdlog "$GH/gabime/spdlog/archive/refs/tags/vVERSION.tar.gz" &
fetch target/taglib "$GH/taglib/taglib/releases/download/vVERSION/taglib-VERSION.tar.gz" &
fetch target/tinyxml2 "$GH/leethomason/tinyxml2/archive/refs/tags/VERSION.tar.gz" &
fetch target/libdvdcss "$VLC/libdvdcss/VERSION/libdvdcss-VERSION.tar.bz2" &
fetch target/libdvdnav "$VLC/libdvdnav/VERSION/libdvdnav-VERSION.tar.bz2" &
fetch target/libdvdread "$VLC/libdvdread/VERSION/libdvdread-VERSION.tar.bz2" &
wait
