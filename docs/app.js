(() => {
    const PRESETS = [
        { name: "Silencio", yellow: 48, red: 58 },
        { name: "Bajo", yellow: 58, red: 68 },
        { name: "Grupo", yellow: 68, red: 78 },
    ];

    let presetIdx = 1; // Bajo
    let semaforoView = false;
    let muted = false;

    const screenEl = document.getElementById("sim-screen");
    const presetPillEl = document.getElementById("sim-preset-pill");
    const statusPillEl = document.getElementById("sim-status-pill");
    const dbNumEl = document.getElementById("sim-db-num");
    const barFillEl = document.getElementById("sim-bar-fill");
    const tickYEl = document.getElementById("sim-tick-y");
    const tickREl = document.getElementById("sim-tick-r");
    const hintBEl = document.getElementById("sim-hint-b");
    const sliderEl = document.getElementById("sim-slider");
    const sliderValEl = document.getElementById("sim-slider-val");
    const btnA = document.getElementById("sim-btn-a");
    const btnB = document.getElementById("sim-btn-b");
    const btnC = document.getElementById("sim-btn-c");

    function dbToPct(db) {
        const pct = ((db - 30) / (100 - 30)) * 100;
        return Math.max(0, Math.min(100, pct));
    }

    function updateSim() {
        const db = Number(sliderEl.value);
        const preset = PRESETS[presetIdx];

        let stateClass = "state-green";
        if (db >= preset.red) {
            stateClass = "state-red";
        } else if (db >= preset.yellow) {
            stateClass = "state-yellow";
        }

        screenEl.className = `device-screen ${stateClass}${semaforoView ? " view-semaforo" : ""}`;
        presetPillEl.textContent = preset.name;
        statusPillEl.textContent = muted ? "Mudo · 88%" : "88%";
        hintBEl.textContent = muted ? "B: Activar" : "B: Silenc.";
        dbNumEl.textContent = String(db);
        sliderValEl.textContent = `${db} dB`;

        barFillEl.style.width = `${dbToPct(db).toFixed(1)}%`;
        tickYEl.style.left = `${dbToPct(preset.yellow).toFixed(1)}%`;
        tickREl.style.left = `${dbToPct(preset.red).toFixed(1)}%`;
    }

    function toggleView() {
        semaforoView = !semaforoView;
        updateSim();
    }

    screenEl.addEventListener("click", toggleView);
    screenEl.addEventListener("keydown", (e) => {
        if (e.key === "Enter" || e.key === " ") {
            e.preventDefault();
            toggleView();
        }
    });

    btnA.addEventListener("click", () => {
        presetIdx = (presetIdx + 1) % PRESETS.length;
        updateSim();
    });

    btnB.addEventListener("click", () => {
        muted = !muted;
        updateSim();
    });

    btnC.addEventListener("click", toggleView);
    sliderEl.addEventListener("input", updateSim);
    updateSim();

    // Environment & Web Serial diagnostics
    const browserNotice = document.getElementById("browser-notice");
    const protocolNotice = document.getElementById("protocol-notice");

    if (window.location.protocol === "file:") {
        protocolNotice.textContent =
            "Has abierto este archivo con file://. Web Serial requiere HTTPS (GitHub Pages) o un servidor local (por ejemplo: python3 -m http.server 8000 dentro de la carpeta docs/).";
        protocolNotice.classList.add("visible");
    } else if (!("serial" in navigator)) {
        browserNotice.textContent =
            "Tu navegador actual no soporta la API Web Serial. Abre esta página en Google Chrome, Microsoft Edge o Opera de escritorio, o usa el archivo .bin descargable con esptool.";
        browserNotice.classList.add("visible");
    }

    // Always bust browser/CDN cache on manifest.json so esp-web-tools fetches the newest build
    const cacheBust = Date.now();
    const manifestUrl = `./manifest.json?t=${cacheBust}`;
    const installBtn = document.getElementById("esp-install-btn");
    if (installBtn) {
        installBtn.setAttribute("manifest", manifestUrl);
    }

    // Read firmware version & app binary size dynamically
    fetch(manifestUrl, { cache: "no-store" })
        .then((res) => (res.ok ? res.json() : null))
        .then((manifest) => {
            if (manifest && manifest.version) {
                const verEl = document.getElementById("fw-version");
                verEl.textContent = `v${manifest.version}`;
            }
        })
        .catch(() => {});

    fetch(`./firmware/noise_indicator.bin?t=${cacheBust}`, { method: "HEAD", cache: "no-store" })
        .then((res) => {
            const bytes = Number(res.headers.get("content-length") || 0);
            const sizeEl = document.getElementById("fw-size");
            if (bytes > 0) {
                sizeEl.textContent = `${Math.round(bytes / 1024)} KB`;
            } else {
                sizeEl.textContent = "Listo";
            }
        })
        .catch(() => {
            const sizeEl = document.getElementById("fw-size");
            sizeEl.textContent = "Ver carpeta firmware/";
        });
})();
