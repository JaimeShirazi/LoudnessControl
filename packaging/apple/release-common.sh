# Shared by the macOS installer and iPad archive entry points.
die() { printf '%s\n' "$*" >&2; exit 1; }

release_checkout() {
    cd "$(cd -- "$(dirname -- "$0")/../.." && pwd -P)"
    root=$PWD
    version=$(sed -nE 's/^[[:blank:]]*project\(LoudnessControl[[:blank:]]+VERSION[[:blank:]]+([^[:blank:]]+)[[:blank:]]+LANGUAGES.*/\1/p' CMakeLists.txt)
    [[ $version =~ ^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$ ]] || die 'Invalid CMake project version.'
    for field in "${BASH_REMATCH[@]:1}"; do
        (( field <= 255 )) || die 'CMake project version fields must be at most 255.'
    done
    tag=v$version
    commit=$(git rev-parse HEAD)
    [[ $(git rev-parse --quiet --verify "refs/tags/$tag^{commit}") == "$commit" ]] || die "Check out the release commit tagged $tag."
    submodules=$(git submodule status --recursive)
    [[ $submodules == *JUCE* ]] || die 'Initialise recursive submodules before releasing.'
    if printf '%s\n' "$submodules" | grep -qE '^[-+U]'; then die 'Use the pinned recursive submodule revisions.'; fi
    [[ -z $(git status --porcelain --ignore-submodules=none) ]] || die 'Release requires a clean checkout and submodules.'
    mkdir -p build/release
    run=$(mktemp -d "$root/build/release/$1-$version.XXXXXXXX")
    export LOUDNESS_CMAKE_SCOPE="release/${run##*/}/"
    exec > >(tee "$run/build.log") 2>&1
    printf 'Run: %s\nTag: %s\nCommit: %s\nSubmodules:\n%s\n' "$run" "$tag" "$commit" "$submodules"
    git --version
    cmake --version
    xcodebuild -version
    sw_vers
}
