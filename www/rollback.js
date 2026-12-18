// Keep recovery independent of settings parsing and the remote update server.
const rollbackButton = document.getElementById("rollbackBtn");
const backupStatus = document.getElementById("backupStatus");
let reverting = false;

async function refreshBackup() {
    if (reverting) return;
    rollbackButton.disabled = true;
    backupStatus.textContent = "Checking the backup partition…";
    try {
        const response = await fetch("/api/ota/rollback", {cache: "no-store"});
        if (!response.ok) throw new Error();
        const backup = await response.json();
        if (reverting) return;
        document.getElementById("otaCurrentVersion").textContent = backup.current;
        if (!backup.id) {
            backupStatus.textContent = backup.error || "No backup available.";
            return;
        }
        const target = backup.version || backup.id.slice(0, 12);
        backupStatus.textContent = "Backup version: " + target;
        rollbackButton.onclick = () => revertFirmware(backup.id, target);
        rollbackButton.disabled = false;
    } catch {
        backupStatus.textContent = "Could not check the backup. Reopen System to retry.";
    }
}

async function revertFirmware(id, target) {
    if (reverting || !window.confirm(`Revert to firmware ${target} and restart now? Saved settings will be kept.`)) return;
    reverting = true;
    rollbackButton.disabled = true;
    backupStatus.textContent = "Verifying backup firmware…";
    const controls = ["otaCheckBtn", "otaUpdateBtn", "refRebootBtn"].map(key => document.getElementById(key));
    const disabled = controls.map(button => button.disabled);
    controls.forEach(button => button.disabled = true);
    try {
        const response = await fetch("/api/ota/rollback", {
            method: "POST",
            headers: {"X-Backup-ID": id}
        });
        if (response.ok) {
            backupStatus.textContent = `Restarting with firmware ${target}. Reload this page when the device reconnects.`;
            return;
        }
        backupStatus.textContent = response.status === 409
            ? "Firmware is busy or the backup changed. Reopen System to check again."
            : "Could not select the backup. Reopen System to retry.";
    } catch {
        backupStatus.textContent = "Connection lost. Reload the page to check the running version.";
        return;
    }
    reverting = false;
    controls.forEach((button, i) => button.disabled = disabled[i]);
}

document.getElementById("nav-3-tab").addEventListener("shown.bs.tab", refreshBackup);
