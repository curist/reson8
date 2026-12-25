# SPDX-License-Identifier: MPL-2.0
# (sourced) h1_sums LABEL DIR: DIR's renders against tests/host/h1_ref/golden — every case's sha256 (SUMS, default
# golden/SHA256SUMS), every case present, and the full cases byte for byte. Prints the cases that differ; exit 1 then.
h1_sums() {
    _g=tests/host/h1_ref/golden
    _s="${SUMS:-$PWD/$_g/SHA256SUMS}"
    _n=$(wc -l < "$_s" | tr -d ' ')
    _have=$(ls "$2"/*.f32 2>/dev/null | wc -l | tr -d ' ')
    if [ "$_have" != "$_n" ]; then
        echo "$1: FAIL $_have renders for $_n sums"
        return 1
    fi
    if ! _bad=$(cd "$2" && shasum -a 256 -c "$_s" 2>&1 | grep -v ': OK$'); then
        _bad=""
    fi
    for _c in $(cat $_g/FULL); do
        cmp -s "$2/$_c.f32" "$_g/$_c.f32" || _bad="$_bad
$_c.f32: FULL differs ($(cmp "$2/$_c.f32" "$_g/$_c.f32" 2>&1 | head -1))"
    done
    if [ -n "$_bad" ]; then
        echo "$1: FAIL"
        echo "$_bad" | sed '/^$/d; s/^/  /' | head -20
        return 1
    fi
    echo "$1: $_n cases byte for byte"
}
