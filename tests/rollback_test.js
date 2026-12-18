// Run with node --test tests/rollback_test.js. No connection to a device.
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

const script = fs.readFileSync(path.join(__dirname, "../www/rollback.js"), "utf8");
const backup = {current: "1.1", version: "1.0", id: "ab".repeat(32)};

async function openSystem(info, confirm, postStatus = 200) {
    const calls = [];
    const elements = {calls};
    let open;
    const document = {
        getElementById(id) {
            return elements[id] ??= {
                disabled: false,
                addEventListener(event, callback) {
                    assert.equal(id, "nav-3-tab");
                    assert.equal(event, "shown.bs.tab");
                    open = callback;
                }
            };
        }
    };
    async function fetch(url, options) {
        assert.equal(url, "/api/ota/rollback");
        calls.push(options);
        if (options.method === "POST") return {ok: postStatus === 200, status: postStatus};
        return {ok: true, json: async () => info};
    }
    vm.runInNewContext(script, {document, fetch, window: {confirm}});
    await open();
    return elements;
}

test("no valid backup leaves the action disabled", async () => {
    const ui = await openSystem({current: "1.1", error: "No backup"});
    assert.equal(ui.rollbackBtn.disabled, true);
    assert.equal(ui.backupStatus.textContent, "No backup");
    assert.equal(ui.calls.length, 1);
});

test("canceling makes no change", async () => {
    const ui = await openSystem(backup, () => false);
    assert.equal(ui.rollbackBtn.disabled, false);
    await ui.rollbackBtn.onclick();
    assert.equal(ui.calls.length, 1);
});

test("confirmation selects the displayed image once", async () => {
    const ui = await openSystem(backup, message => message.includes(backup.version));
    assert.equal(ui.otaCurrentVersion.textContent, backup.current);
    assert.match(ui.backupStatus.textContent, /1\.0/);
    await ui.rollbackBtn.onclick();
    await ui.rollbackBtn.onclick();
    assert.equal(ui.calls.length, 2);
    assert.equal(ui.calls[1].method, "POST");
    assert.equal(ui.calls[1].headers["X-Backup-ID"], backup.id);
    assert.equal(ui.rollbackBtn.disabled, true);
    assert.match(ui.backupStatus.textContent, /Restarting/);
});

test("busy or replaced image requires another check", async () => {
    const ui = await openSystem(backup, () => true, 409);
    await ui.rollbackBtn.onclick();
    assert.equal(ui.rollbackBtn.disabled, true);
    assert.equal(ui.otaCheckBtn.disabled, false);
    assert.match(ui.backupStatus.textContent, /Reopen System/);
});
