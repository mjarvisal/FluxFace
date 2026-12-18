function setupSpectrum(panel, limits, config, settings, send) {
    const saved = {};
    for (const [key, setting] of Object.entries(settings)) {
        saved[key] = config.Spectrum?.[key] ?? setting.defaultValue;
    }
    const controls = [["Hue", "°"], ["Sat", "%"], ["Value", "%"]];
    function endpoint(side, title) {
        return `<fieldset class="col-sm-6">
            <legend class="fs-5">${title} <span id="${side}Chip" class="badge border">&nbsp; &nbsp;</span></legend>
            <label class="w-100 mb-2">Price (c/kWh)
                <input class="form-control" type="number" required step="0.01" min="-100000" max="100000"
                    id="${side}Price" value="${(saved[side] / 100).toFixed(2)}">
            </label>
            ${controls.map(([key, unit]) => {
                const id = side + key;
                const {min, max} = settings[id];
                return `<label class="w-100">${key === "Sat" ? "Saturation" : key === "Value" ? "Brightness" : key}
                    <span class="float-end"><output id="${id}Out"></output>${unit}</span>
                    <input type="range" class="form-range" id="${id}" min="${min}" max="${max}">
                </label>`;
            }).join("")}
        </fieldset>`;
    }
    panel.innerHTML = `
        <label class="w-100 mb-3">Color mode
            <select class="form-select" id="colorMode">
                <option value="fixed">Fixed limits</option>
                <option value="spectrum">Spectrum</option>
            </select>
        </label>
        <div id="editor">
            <div class="row g-3">${endpoint("low", "Low price")}${endpoint("high", "High price")}</div>
            <label class="w-100 my-2">Hue direction
                <select id="direction" class="form-select">
                    <option value="down">Decreasing · green → yellow → red</option>
                    <option value="up">Increasing · green → blue → red</option>
                </select>
            </label>
            <p class="form-text">Matching hues make a full turn. Prices outside the range keep the nearest endpoint color.</p>
            <div id="preview">
                <div id="gradient" class="rounded border" style="height:2rem"></div>
                <div class="d-flex justify-content-between small"><span id="startPrice"></span><span id="endPrice"></span></div>
                <label class="w-100 my-2">Test price (c/kWh)
                    <input type="number" class="form-control" step="0.01" id="sample">
                </label>
                <div class="mb-3"><span id="sampleChip" class="badge border">&nbsp; &nbsp;</span> <output id="result"></output></div>
            </div>
            <p class="text-danger" role="alert" id="rangeError"></p>
        </div>
        <button type="button" class="btn btn-primary" id="applyScale">Apply color mode</button>
        <span class="ms-2" role="status" id="saveStatus"></span>`;

    const get = id => panel.querySelector("#" + id);
    const apply = get("applyScale");
    const status = get("saveStatus");
    get("colorMode").value = saved.enabled ? "spectrum" : "fixed";
    get("direction").value = saved.reverse ? "down" : "up";
    for (const side of ["low", "high"]) {
        for (const [key] of controls) get(side + key).value = saved[side + key];
    }
    get("sample").value = ((saved.low + saved.high) / 200).toFixed(2);

    function update() {
        const enabled = get("colorMode").value === "spectrum";
        get("editor").hidden = !enabled;
        limits.hidden = enabled;
        apply.disabled = false;
        status.textContent = "";
        if (!enabled) return {...saved, enabled};

        const s = {enabled, reverse: get("direction").value === "down"};
        for (const side of ["low", "high"]) {
            const price = get(side + "Price");
            s[side] = price.validity.valid ? Math.round(price.valueAsNumber * 100) : NaN;
            for (const [key] of controls) {
                const id = side + key;
                s[id] = get(id).valueAsNumber;
                get(id + "Out").value = s[id];
            }
        }
        let sweep = s.highHue - s.lowHue;
        if (s.reverse && sweep >= 0) sweep -= 360;
        if (!s.reverse && sweep <= 0) sweep += 360;
        function color(t) {
            const hue = (360 + s.lowHue + sweep * t) % 360;
            const sat = (s.lowSat + t * (s.highSat - s.lowSat)) / 100;
            const value = (s.lowValue + t * (s.highValue - s.lowValue)) / 100;
            const rgb = [0, 4, 2].map(offset => {
                const ramp = Math.abs((hue / 60 + offset) % 6 - 3) - 1;
                return Math.round(255 * value * (1 - sat * (1 - Math.min(1, Math.max(0, ramp)))));
            });
            return {hue, css: "rgb(" + rgb.join(", ") + ")"};
        }
        get("lowChip").style.background = color(0).css;
        get("highChip").style.background = color(1).css;
        const invalid = !(s.high > s.low);
        apply.disabled = get("preview").hidden = invalid;
        get("rangeError").textContent = invalid ? "Use prices with up to two decimals. High must exceed low." : "";
        if (invalid) return;
        get("gradient").style.background = "linear-gradient(to right," +
            Array.from({length: 121}, (_, i) => color(i / 120).css).join(",") + ")";
        get("startPrice").textContent = (s.low / 100).toFixed(2);
        get("endPrice").textContent = (s.high / 100).toFixed(2);
        const sample = get("sample");
        const tick = Math.round(sample.valueAsNumber * 100);
        const valid = Number.isFinite(tick) && sample.validity.valid;
        get("sampleChip").hidden = !valid;
        if (valid) {
            const c = color(Math.max(0, Math.min(1, (tick - s.low) / (s.high - s.low))));
            get("sampleChip").style.background = c.css;
            get("result").value = c.hue.toFixed(2) + "° · " + c.css;
        } else get("result").value = "Enter a price in 0.01 steps.";
        return s;
    }
    panel.oninput = update;
    apply.onclick = async () => {
        const next = update();
        if (!next) return;
        panel.inert = true;
        status.textContent = "Saving…";
        try {
            if (!await send({...config, Spectrum: next})) throw new Error();
            config.Spectrum = next;
            Object.assign(saved, next);
            status.textContent = "Saved";
        } catch {
            status.textContent = "Save failed. Try again.";
        } finally {
            panel.inert = false;
        }
    };
    update();
}
