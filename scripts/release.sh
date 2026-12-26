#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PKGBUILD="$REPO_ROOT/packaging/arch/PKGBUILD"
ARCH_CHANGELOG="$REPO_ROOT/packaging/arch/CHANGELOG"
UBUNTU_CHANGELOG="$REPO_ROOT/packaging/ubuntu/changelog"
FEDORA_SPEC="$REPO_ROOT/packaging/fedora/envwalk.spec"
FILES=(packaging/arch/PKGBUILD packaging/arch/CHANGELOG packaging/ubuntu/changelog packaging/fedora/envwalk.spec)

trap 'make clean -C "$REPO_ROOT" 2>/dev/null' EXIT

usage() {
  echo "Usage: $(basename "$0") [--dry-run|--preview] <major|minor|fix>"
  echo "  --dry-run   show diff and revert changes"
  echo "  --preview   show diff and keep changes without committing"
  exit 1
}

DRY_RUN=0
PREVIEW=0
BUMP=""

for arg in "$@"; do
  case "$arg" in
    --dry-run|-n) DRY_RUN=1 ;;
    --preview|-p) PREVIEW=1 ;;
    major|minor|fix) BUMP="$arg" ;;
    *) usage ;;
  esac
done

[ -z "$BUMP" ] && usage

# Ensure clean working tree
cd "$REPO_ROOT"
if ! git diff --quiet || ! git diff --cached --quiet; then
  echo "Error: dirty working tree — commit or stash changes first"
  exit 1
fi

# Run tests and verify release build
echo "Running tests..."
make test
echo "Building release..."
make release
echo "All checks passed."
echo ""

# Read current version
CUR_VER=$(grep '^pkgver=' "$PKGBUILD" | cut -d= -f2)
CUR_REL=$(grep '^pkgrel=' "$PKGBUILD" | cut -d= -f2)

MAJOR="${CUR_VER%%.*}"
MINOR="${CUR_VER##*.}"

# Compute new version
case "$BUMP" in
  major) NEW_VER="$((MAJOR+1)).0"; NEW_REL=1 ;;
  minor) NEW_VER="${MAJOR}.$((MINOR+1))"; NEW_REL=1 ;;
  fix)   NEW_VER="$CUR_VER"; NEW_REL=$((CUR_REL+1)) ;;
esac

echo "Bumping $CUR_VER-$CUR_REL → $NEW_VER-$NEW_REL ($BUMP)"

# --- Update PKGBUILD version lines ---
sed -i "s/^pkgver=.*/pkgver=$NEW_VER/" "$PKGBUILD"
sed -i "s/^pkgrel=.*/pkgrel=$NEW_REL/" "$PKGBUILD"

# --- Update Fedora spec version lines ---
sed -i "s/^\(Version: *\).*/\1$NEW_VER/; s/^\(Release: *\).*/\1$NEW_REL%{?dist}/" "$FEDORA_SPEC"

# --- Build change list from git commits since last tag ---
LAST_TAG=$(git describe --tags --abbrev=0 2>/dev/null || true)
if [ -z "$LAST_TAG" ]; then
  CHANGES="  * Initial release."
else
  CHANGES=$(git log --pretty=format:"  * %s" "${LAST_TAG}..HEAD")
  [ -z "$CHANGES" ] && CHANGES="  * No changes."
fi

# --- Prepend entry to packaging/arch/CHANGELOG ---
DATE_SHORT=$(date +%Y-%m-%d)
NEW_ARCH_ENTRY="$NEW_VER-$NEW_REL ($DATE_SHORT)
$CHANGES

"
if [ -f "$ARCH_CHANGELOG" ]; then
  printf '%s' "$NEW_ARCH_ENTRY" | cat - "$ARCH_CHANGELOG" > /tmp/envwalk_CHANGELOG.new
  mv /tmp/envwalk_CHANGELOG.new "$ARCH_CHANGELOG"
else
  printf '%s' "$NEW_ARCH_ENTRY" > "$ARCH_CHANGELOG"
fi

# --- Prepend entry to packaging/ubuntu/changelog ---
DATE_RFC=$(date -R)
NEW_UBUNTU_ENTRY="envwalk ($NEW_VER-$NEW_REL) unstable; urgency=low

$CHANGES

 -- Natanael Rodrigo Zimmer <nrzimmer@gmail.com>  $DATE_RFC

"
printf '%s' "$NEW_UBUNTU_ENTRY" | cat - "$UBUNTU_CHANGELOG" > /tmp/envwalk_ubuntu_changelog.new
mv /tmp/envwalk_ubuntu_changelog.new "$UBUNTU_CHANGELOG"

# --- Prepend entry to the Fedora spec changelog ---
{
  sed '/^%changelog$/q' "$FEDORA_SPEC"
  echo "* $(LC_ALL=C date '+%a %b %d %Y') Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - $NEW_VER-$NEW_REL"
  echo "$CHANGES" | sed 's/^  \* /- /; s/%/%%/g'
  echo ""
  sed '1,/^%changelog$/d' "$FEDORA_SPEC"
} > /tmp/envwalk_spec.new
mv /tmp/envwalk_spec.new "$FEDORA_SPEC"

# --- Show diff ---
echo ""
GIT_PAGER=cat git diff -- "${FILES[@]}"

# --- Commit, tag, push ---
if [ "$DRY_RUN" -eq 1 ]; then
  echo "Dry run — reverting changes."
  git checkout -- "${FILES[@]}"
elif [ "$PREVIEW" -eq 1 ]; then
  echo "Preview — changes kept, nothing committed."
else
  read -r -p "Commit and push v$NEW_VER-$NEW_REL? [y/N] " CONFIRM
  [[ "$CONFIRM" =~ ^[Yy]$ ]] || { echo "Aborted."; git checkout -- "${FILES[@]}"; exit 1; }
  git add "${FILES[@]}"
  git commit -m "release version $NEW_VER-$NEW_REL"
  git tag "v$NEW_VER-$NEW_REL"
  git push
  git push origin "v$NEW_VER-$NEW_REL"
  gh release create "v$NEW_VER-$NEW_REL" \
    --title "v$NEW_VER-$NEW_REL" \
    --notes "$CHANGES"
  echo ""
  echo "Released v$NEW_VER-$NEW_REL"
fi
