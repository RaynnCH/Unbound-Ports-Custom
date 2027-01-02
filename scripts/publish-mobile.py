"""Release the packages from one successful Mobile builds run with the approved notes."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import android_mod_sdk

REPO = "linkzenic/Unbound-Ports"
ROOT = Path(__file__).resolve().parents[1]
FILES = Path("release-files")
PLATFORMS = {"Android": "apk", "iOS": "ipa", "tvOS": "ipa"}
ANDROID_HOTFIX = os.environ.get("ANDROID_HOTFIX") == "true"


def api(path):
    return json.loads(subprocess.check_output(["gh", "api", f"repos/{REPO}" + path]))


def require(condition, message):
    if not condition:
        sys.exit(message)


def wait_for_metadata(fetch, predicate, attempts=10, delay=3):
    """Allow GitHub's read-after-write metadata to catch up without repeating a write."""
    value = None
    for attempt in range(attempts):
        value = fetch()
        if value is not None and predicate(value):
            return value
        if attempt + 1 < attempts:
            time.sleep(delay)
    return value


def release_parts():
    tag = os.environ["RELEASE_TAG"]
    match = re.fullmatch(r"v(\d+\.\d+\.\d+)(?:-([a-z]+)\.(\d+))?", tag)
    require(match, "Invalid mobile release tag")
    return match.groups()


def wait():
    run_id = os.environ["BUILD_RUN"]
    require(re.fullmatch(r"[1-9][0-9]*", run_id), "Expected a numeric Actions run ID")
    version, channel, iteration = release_parts()
    allowed_branches = {"main"}
    if channel:
        allowed_branches.add(f"release-{channel}.{iteration}")
    while True:
        run = api(f"/actions/runs/{run_id}")
        require(run["path"] == ".github/workflows/mobile-builds.yml"
                and run["head_repository"]["full_name"] == REPO and run["head_branch"] in allowed_branches
                and run["event"] in ("push", "workflow_dispatch"), "Expected a main or matching release-branch Mobile builds run")
        require(re.fullmatch(r"[0-9a-f]{40}", run["head_sha"]), "Invalid build commit")
        if run["status"] == "completed":
            break
        time.sleep(45)
    require(run["conclusion"] == "success", "Mobile builds did not pass")
    ancestry = api(f"/compare/{run['head_sha']}...main")
    require(ancestry["merge_base_commit"]["sha"] == run["head_sha"],
            "The selected build commit is not on main")
    jobs = api(f"/actions/runs/{run_id}/jobs?filter=latest&per_page=100")["jobs"]
    required_jobs = ("support", "android") if ANDROID_HOTFIX else ("support", "android", "apple (iOS,", "apple (tvOS,")
    for name in required_jobs:
        require(any((j["name"] == name or (name.endswith(",") and j["name"].startswith(name)))
                    and j["conclusion"] == "success" for j in jobs), f"Missing successful {name} job")
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        print("commit=" + run["head_sha"], file=output)


def verify():
    version, channel, iteration = release_parts()
    metadata = json.loads(Path("candidate/port-version.json").read_text())
    require(metadata["version"] == version and (metadata["channel"] or "") ==
            (f"{channel}.{iteration}" if channel else ""), "Tag does not match the selected build")
    suffix = channel + iteration if channel else version
    commit = os.environ["RELEASE_COMMIT"]
    require(re.fullmatch(r"[0-9a-f]{40}", commit), "Expected the Android build's exact source commit")
    values = os.environ.pop("PRIVATE_VALUES")
    patterns = json.loads(values or "{}")
    require(isinstance(patterns, dict) and any(patterns.values()),
            "Release privacy patterns must be configured")
    notes = os.environ["RELEASE_NOTES"]
    require(notes.strip(), "Missing approved notes")
    FILES.mkdir()
    with tempfile.TemporaryDirectory(dir=os.environ["RUNNER_TEMP"]) as tmp:
        stage = Path(tmp)
        private = stage / "privacy-values.json"
        private.write_text(values)
        private.chmod(0o600)
        note_file = stage / "notes.md"
        note_file.write_bytes(notes.encode())
        checksums = []
        for platform, ext in PLATFORMS.items():
            name = "Unbound-" + platform
            folder = stage / name
            target = FILES / f"{name}-{suffix}.{ext}"
            if ANDROID_HOTFIX and platform != "Android":
                release = api("/releases/tags/" + os.environ["RELEASE_TAG"])
                require(not release["draft"], "Expected an existing published release")
                asset = next((a for a in release["assets"] if a["name"] == target.name), None)
                require(asset and asset.get("digest"), f"Missing existing {platform} release asset")
                subprocess.run(["gh", "release", "download", os.environ["RELEASE_TAG"], "-R", REPO,
                                "-p", target.name, "-O", target], check=True)
                digest = hashlib.sha256(target.read_bytes()).hexdigest()
                require(asset["digest"] == "sha256:" + digest, f"Existing {platform} checksum failed")
            else:
                subprocess.run(["gh", "run", "download", os.environ["BUILD_RUN"], "-R", REPO,
                                "-n", name, "-D", folder], check=True)
                package = folder / f"{name}.{ext}"
                digest = hashlib.sha256(package.read_bytes()).hexdigest()
                require((folder / (package.name + ".sha256")).read_text().split() == [digest, package.name],
                        f"{platform} checksum failed")
                report_platform = "android" if platform == "Android" else platform
                require(json.loads((folder / f"privacy-{report_platform}.json")
                                   .read_text())["passed"] is True, f"{platform} build privacy check failed")
                shutil.move(package, target)
            checksums.append(f"{digest}  {target.name}\n")
            if platform == "Android":
                sdk_target = FILES / f"Unbound-{suffix}-Android-ModSdk.zip"
                built_sdk = folder / "Unbound-Android-ModSdk.zip"
                if built_sdk.exists():
                    sdk_digest = hashlib.sha256(built_sdk.read_bytes()).hexdigest()
                    require((folder / (built_sdk.name + ".sha256")).read_text().split() == [sdk_digest, built_sdk.name],
                            "Android SDK checksum failed")
                    require(json.loads((folder / "privacy-android-sdk.json").read_text())["passed"] is True,
                            "Android SDK build privacy check failed")
                    android_mod_sdk.verify(built_sdk, commit, target)
                    shutil.move(built_sdk, sdk_target)
                else:
                    # Older successful build runs predate the SDK artifact. Use their exact APK.
                    android_mod_sdk.create(target, sdk_target, commit)
                checksums.append(f"{hashlib.sha256(sdk_target.read_bytes()).hexdigest()}  {sdk_target.name}\n")
        (FILES / "SHA256SUMS.txt").write_text("".join(checksums))
        # Reports can identify a matching file. Keep them on the temporary runner.
        subprocess.run([sys.executable, ROOT / "scripts/verify-release-privacy.py", "--source", "candidate",
                        "--private-values", private, "--report", stage / "privacy.json", FILES, note_file],
                       stdout=subprocess.DEVNULL, check=True)
    print("Package checksums and release privacy checks passed.")


def publish():
    version, channel, iteration = release_parts()
    tag = os.environ["RELEASE_TAG"]
    commit = os.environ["RELEASE_COMMIT"]
    notes = os.environ["RELEASE_NOTES"]
    suffix = channel + iteration if channel else version
    files = {f"Unbound-{p}-{suffix}.{ext}" for p, ext in PLATFORMS.items()}
    files.update({"SHA256SUMS.txt", f"Unbound-{suffix}-Android-ModSdk.zip"})
    require({p.name for p in FILES.iterdir()} == files, "Unexpected release assets")
    subprocess.run(["sha256sum", "--check", "SHA256SUMS.txt"], cwd=FILES, check=True)
    hashes = {name: "sha256:" + hashlib.sha256((FILES / name).read_bytes()).hexdigest() for name in files}
    require(re.fullmatch("[0-9a-f]{40}", commit) and api("")["full_name"] == REPO, "Wrong release destination")
    # The API includes drafts for the authenticated repository token.
    def current():
        pages = json.loads(subprocess.check_output(["gh", "api", "--paginate", "--slurp",
                                                    f"repos/{REPO}/releases?per_page=100"]))
        return next((r for page in pages for r in page if r["tag_name"] == tag), None)

    title = "Unbound " + tag
    def matches_approval(release):
        return (release["target_commitish"] == commit and release["name"] == title
                and release["prerelease"] == bool(channel)
                and release["body"].replace("\r\n", "\n") == notes.replace("\r\n", "\n"))

    release = current()
    if ANDROID_HOTFIX:
        require(release and not release["draft"] and release["name"] == title
                and release["prerelease"] == bool(channel), "Expected existing published release")
        require(notes.startswith(release["body"].rstrip() + "\n"), "Hotfix notes must preserve the existing notes")
        existing = {a["name"]: a["digest"] for a in release["assets"]}
        android = f"Unbound-Android-{suffix}.apk"
        changed = {android, f"Unbound-{suffix}-Android-ModSdk.zip", "SHA256SUMS.txt"}
        require(existing.keys() <= hashes.keys() and hashes.keys() - changed <= existing.keys()
                and all(existing[name] == hashes[name] for name in hashes.keys() - changed),
                "Existing Apple release assets changed")
        subprocess.run(["gh", "release", "upload", tag, "-R", REPO, "--clobber",
                        *(FILES / name for name in sorted(changed))], check=True)
        uploaded = wait_for_metadata(current, lambda r: {a["name"]: a["digest"] for a in r["assets"]} == hashes)
        require(uploaded and {a["name"]: a["digest"] for a in uploaded["assets"]} == hashes,
                "Hotfix asset verification failed")
        subprocess.run(["gh", "release", "edit", tag, "-R", REPO, "--notes-file", "-"],
                       input=notes.encode(), check=True)
        published = wait_for_metadata(current, lambda r: r["body"].rstrip() == notes.rstrip()
                                      and {a["name"]: a["digest"] for a in r["assets"]} == hashes)
        require(published and published["body"].rstrip() == notes.rstrip()
                and {a["name"]: a["digest"] for a in published["assets"]} == hashes,
                "Hotfix release verification failed")
        print(published["html_url"])
        return
    if not release:
        refs = api("/git/matching-refs/tags/" + tag)
        require(all(r["ref"] != "refs/tags/" + tag for r in refs), "Release tag already exists")
        subprocess.run(["gh", "release", "create", tag, "-R", REPO, "--draft", "--target", commit,
                        "--title", title, "--notes-file", "-", "--prerelease=" + str(bool(channel)).lower()],
                       input=notes.encode(), check=True)
        release = wait_for_metadata(current, matches_approval)
    require(release and matches_approval(release), "Existing release differs from the approved release")
    existing = {asset["name"]: asset["digest"] for asset in release["assets"]}
    require(all(hashes.get(name) == digest for name, digest in existing.items()), "Conflicting release assets")
    if release["draft"]:
        missing = sorted(files - existing.keys())
        if missing:
            subprocess.run(["gh", "release", "upload", tag, "-R", REPO, *(FILES / name for name in missing)], check=True)
        uploaded = wait_for_metadata(current, lambda r: {a["name"]: a["digest"] for a in r["assets"]} == hashes)
        require(uploaded and {a["name"]: a["digest"] for a in uploaded["assets"]} == hashes, "Uploaded asset mismatch")
        subprocess.run(["gh", "release", "edit", tag, "-R", REPO, "--draft=false",
                        "--latest=" + str(not channel).lower()], check=True)
    published = wait_for_metadata(current, lambda r: not r["draft"]
                                  and {a["name"]: a["digest"] for a in r["assets"]} == hashes)
    require(published and not published["draft"] and {a["name"]: a["digest"] for a in published["assets"]} == hashes
            and api("/commits/" + tag)["sha"] == commit, "Published release verification failed")
    print(published["html_url"])


if __name__ == "__main__":
    require(os.environ["GITHUB_REPOSITORY"] == REPO and os.environ["GITHUB_REF"] == "refs/heads/main"
            and os.environ["GITHUB_ACTOR"] == os.environ["GITHUB_TRIGGERING_ACTOR"] == "linkzenic",
            "Expected an approved Linkzenic release run")
    {"wait": wait, "verify": verify, "publish": publish}[sys.argv[1]]()
