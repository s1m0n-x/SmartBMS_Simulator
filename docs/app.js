(() => {
  // =========================================================================
  // i18n (DE / EN)
  // =========================================================================
  const I18N = {
    en: {
      subtitle: "ESP32-C3-Zero",
      connect: "Connect USB", disconnect: "Disconnect",
      topFlashBtn: "Flasher",
      mcpBtn: "AI / MCP",
      mcpPill: "AI / MCP · Port Free",
      mcpPausedBanner: "USB port released for AI / MCP — WebSerial is paused so your IDE AI agent can control & sniff the ESP32-C3 directly.",
      mcpBusyBanner: "USB port is currently in use by your AI / MCP server — ask the AI to release the port (or stop MITM) and click Resume again.",
      mcpResumeBtn: "Resume WebUI",
      flashTitle: "5-in-1 Firmware Web-Installer (Direct Flash)",
      flashHint: "Connect your ESP32-C3-Zero via USB-C and click 'Flash Firmware' — flashes directly without extra menus, preserves NVS profiles (unless 'Erase NVS' is active), and auto-connects when done.",
      maturityLbl: "Included 5-in-1 Modes & Release Status",
      mDescJbd: "EEPROM save, app auth, 11x shutdown counters & balancing",
      mDescAnt: "ANT App v1 & v2 support, 64-bit alarms/warnings & history",
      mDescDaly: "Dual BLE Modbus V2 & Classic protocol",
      mDescJk: "Telemetry & settings (JK BMS App)",
      mDescMitm: "Live BLE packet proxy & decoder between official app and real BMS",
      alreadyFlashedHint: "Board already flashed? Simply click 'Connect USB' in the top bar — the active BMS mode is detected automatically.",
      jkAlphaTag: "ALPHA · v5 & v6",
      dalyBetaBanner: "DALY Simulator Status: BETA — Supports Daly BLE Modbus V2 & Classic protocol. Edge-case register behaviors may still vary by app version.",
      jkAlphaBanner: "JK Simulator Status: ALPHA — Compatible with JK BMS App v5 & v6 (tested v6.4.10); some newer settings/registers are still in progress.",
      switchingTo: "Switching →",
      flashBtn: "Flash Firmware",
      flashEraseLbl: "Erase NVS",
      flashModalTitle: "Flash Active USB Device",
      flashModalBody: "Flash {TARGET} directly over the connected USB port? After flashing, the ESP32 reboots and automatically reconnects to the Live Controller.",
      flashModalEraseNote: " (Warning: 'Erase NVS' is checked — all saved BMS profiles will be wiped!)",
      flashConfirmBtn: "Flash Now",
      flashStepLoad: "Loading firmware files...",
      flashStepConn: "Entering ESP32 bootloader...",
      flashStepWrite: "Flashing firmware...",
      flashStepBoot: "Done! Rebooting & connecting Live Controller...",
      flashChipMismatch: "Chip mismatch: Connected device is {ACTUAL}, but {EXPECTED} board was selected!",
      noFwPill: "No SmartBMS FW · Flash below",
      noWebSerial: "WebSerial requires Chrome or Edge over HTTPS / localhost.",
      kpiVolt: "Pack Voltage", kpiCurr: "Current", kpiPower: "Power", kpiDelta: "Cell Delta",
      preDrift: "Cell Drift + Balancing",
      ctrlTitle: "Live Parameters & MOSFETs",
      cfgTitle: "Defaults & Sensor Configurator", simReset: "Factory Reset",
      lblAllCells: "All Cells", lblCellDiff: "Cell Diff", lblCurr: "Current", lblCells: "Cell String",
      lblCap: "Capacity", lblNtcNum: "NTC Count", lblTemps: "Temperature Sensors",
      unitPcs: "pcs",
      lblChemPresets: "Chemistry",
      saveNvs: "Save to NVS",
      saveNvsDirty: "● Save to NVS",
      saveNvsDone: "✓ Saved to NVS",
      resetModalTitle: "Restore Factory Defaults",
      resetModalBody: "All saved NVS flash parameters (app EEPROM settings, cell/sensor config & live state) for {BMS} will be erased and reset to factory defaults. Saved profiles of the other 3 BMS types stay intact.",
      cancel: "Cancel",
      resetConfirmBtn: "Reset Active BMS",
      resetAllBtn: "Reset All 4 BMS",
      resetDoneToast: "✓ NVS reset to factory defaults",
      faultTitle: "Protection & Warning Matrix", autoProtLbl: "Live Protection", clearAll: "Clear All", warnSub: "ANT Warnings",
      cntTitle: "Cycle & Shutdown Counters",
      cntZeroBtn: "Zero Fault Counters",
      lblCycles: "Charge Cycles",
      lblChgCount: "Charge Events",
      cntSubLbl: "Protection / Shutdown Counters (uint16)",
      cntOnlyCyclesNote: "The {BMS} protocol natively transmits only the Charge Cycle Counter (editable above), with no numeric per-fault shutdown registers.",
      cellsTitle: "Individual Cell Voltages (Click cell to edit)",
      consoleTitle: "Live Serial Console (115200 baud)", clearLog: "Clear", send: "Send",
      logOff: "Log: Off", logOn: "Log: Normal", logAll: "Log: All",
      mitmTypeTitle: "Target BMS Type & BLE Scan", mitmRescan: "Rescan",
      mitmFound: "Discovered BMS Devices (Click to connect)", mitmNoDev: "Select a BMS type above to start a 5s BLE scan.",
      mitmOptTitle: "Sniffer Options & Logging", mitmHelp: "Help", mitmReboot: "Reboot",
      mitmLogLbl: "Console Log Level", mlog0: "Mute", mlog1: "Writes Only", mlog2: "Decoded", mlog3: "Full Hex",
      mitmConsoleTitle: "Live MITM Capture Log",
      editCellPrompt: "New voltage in V for Cell"
    },
    de: {
      subtitle: "ESP32-C3-Zero",
      connect: "USB verbinden", disconnect: "Trennen",
      topFlashBtn: "Flasher",
      mcpBtn: "AI / MCP",
      mcpPill: "AI / MCP · Port frei",
      mcpPausedBanner: "USB-Port für AI / MCP freigegeben — WebSerial ist pausiert, damit deine IDE-KI direkt mit dem ESP32-C3 arbeiten kann.",
      mcpBusyBanner: "Der USB-Port wird aktuell noch vom AI / MCP-Server gehalten — im KI-Chat kurz den Port freigeben lassen und erneut klicken.",
      mcpResumeBtn: "WebUI fortsetzen",
      flashTitle: "5-in-1 Firmware Web-Installer (1-Klick Direkt-Flash)",
      flashHint: "ESP32-C3-Zero per USB-C anschließen & auf „Firmware flashen“ klicken — flasht direkt ohne Zwischenmenüs, erhält NVS-Profile (sofern „NVS löschen“ aus ist) und verbindet danach automatisch.",
      maturityLbl: "Enthaltene 5-in-1 Modi & Reifegrad",
      mDescJbd: "EEPROM-Save, App-Auth, 11x Abschaltungszähler & Balancing",
      mDescAnt: "ANT-App v1 & v2 kompatibel, 64-Bit Alarme/Warnungen & History",
      mDescDaly: "Dual BLE Modbus V2 & Classic Protokoll",
      mDescJk: "Telemetrie & Settings (JK-BMS App)",
      mDescMitm: "Live BLE-Proxy & Paket-Decoder zwischen App und echtem BMS",
      alreadyFlashedHint: "Board bereits geflasht? Einfach oben rechts auf „USB verbinden“ klicken — der aktive BMS-Modus wird automatisch erkannt.",
      jkAlphaTag: "ALPHA · v5 & v6",
      dalyBetaBanner: "DALY-Simulator Status: BETA — Unterstützt Daly BLE Modbus V2 & Classic Protokoll. Einzelne App-Register befinden sich noch im Beta-Test.",
      jkAlphaBanner: "JK-Simulator Status: ALPHA — Kompatibel mit JK-BMS App v5 & v6 (getestet bis v6.4.10); einzelne neuere Settings/Register noch im Ausbau.",
      switchingTo: "Wechsle →",
      flashBtn: "Firmware flashen",
      flashEraseLbl: "NVS löschen",
      flashModalTitle: "Verbundenen ESP direkt flashen?",
      flashModalBody: "{TARGET} direkt über die aktive USB-Verbindung flashen? Danach startet der ESP automatisch neu und verbindet sich direkt mit dem Live-Controller.",
      flashModalEraseNote: " (Achtung: 'NVS löschen' ist aktiviert — alle gespeicherten BMS-Profile werden gelöscht!)",
      flashConfirmBtn: "Jetzt flashen",
      flashStepLoad: "Lade Firmware-Dateien...",
      flashStepConn: "Verbinde mit ESP-Bootloader...",
      flashStepWrite: "Flashe Firmware...",
      flashStepBoot: "Fertig! Starte ESP neu & verbinde Live-Steuerung...",
      flashChipMismatch: "Falscher Chip erkannt: Verbunden ist {ACTUAL}, ausgewählt wurde aber {EXPECTED}!",
      noFwPill: "Keine SmartBMS-FW · Bitte flashen",
      noWebSerial: "WebSerial benötigt Chrome oder Edge über HTTPS / localhost.",
      kpiVolt: "Gesamtspannung", kpiCurr: "Strom", kpiPower: "Leistung", kpiDelta: "Zell-Delta",
      preDrift: "Zell-Drift + Balancing",
      ctrlTitle: "Live-Parameter & MOSFETs",
      cfgTitle: "Default- & Sensor-Konfigurator", simReset: "Werkseinstellungen",
      lblAllCells: "Alle Zellen", lblCellDiff: "Zell-Diff", lblCurr: "Strom", lblCells: "Zellenzahl",
      lblCap: "Kapazität", lblNtcNum: "Anzahl NTCs", lblTemps: "Temperatursensoren",
      unitPcs: "Stk",
      lblChemPresets: "Chemistry",
      saveNvs: "Im NVS speichern",
      saveNvsDirty: "● Im NVS speichern",
      saveNvsDone: "✓ Im NVS gespeichert",
      resetModalTitle: "Werkseinstellungen wiederherstellen",
      resetModalBody: "Alle im ESP-Speicher (NVS) abgelegten App-/EEPROM-Werte und eigenen Einstellungen für {BMS} werden gelöscht und auf Default zurückgesetzt. Die gespeicherten Profile der anderen 3 BMS-Typen bleiben erhalten.",
      cancel: "Abbrechen",
      resetConfirmBtn: "Aktives BMS zurücksetzen",
      resetAllBtn: "Alle 4 BMS zurücksetzen",
      resetDoneToast: "✓ Speicher auf Default gesetzt",
      faultTitle: "Protection- & Warnbit-Matrix", autoProtLbl: "Echtzeit-Schutz", clearAll: "Alle löschen", warnSub: "ANT Warnungen",
      cntTitle: "Zyklen- & Abschaltungs-Zähler",
      cntZeroBtn: "Fehlerzähler = 0",
      lblCycles: "Ladezyklen",
      lblChgCount: "Ladevorgänge",
      cntSubLbl: "Schutz- & Abschaltungs-Zähler (uint16)",
      cntOnlyCyclesNote: "Das {BMS}-Protokoll überträgt nativ nur den Ladezyklen-Zähler (oben einstellbar), keine numerischen Einzel-Abschaltungszähler.",
      cellsTitle: "Einzelzellspannungen (Zelle anklicken zum Ändern)",
      consoleTitle: "Live Serial-Konsole (115200 Baud)", clearLog: "Leeren", send: "Senden",
      logOff: "Log: Aus", logOn: "Log: Normal", logAll: "Log: Alles",
      mitmTypeTitle: "Ziel-BMS Typ & BLE-Scan", mitmRescan: "Neu scannen",
      mitmFound: "Gefundene BMS-Geräte (Anklicken zum Verbinden)", mitmNoDev: "BMS-Typ oben wählen, um einen 5s BLE-Scan zu starten.",
      mitmOptTitle: "Sniffer-Optionen & Logging", mitmHelp: "Hilfe", mitmReboot: "Neustart",
      mitmLogLbl: "Konsolen-Log-Stufe", mlog0: "Stumm", mlog1: "Nur Writes", mlog2: "Decodiert", mlog3: "Voller Hex",
      mitmConsoleTitle: "Live MITM Mitschnitt",
      editCellPrompt: "Neue Spannung in V für Zelle"
    }
  };

  let lang = (navigator.language || "en").toLowerCase().startsWith("de") ? "de" : "en";
  const $ = (id) => document.getElementById(id);

  function applyLang() {
    const t = I18N[lang];
    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const k = el.getAttribute("data-i18n");
      if (t[k]) el.textContent = t[k];
    });
    $("btnLang").textContent = lang.toUpperCase();
    $("btnConnect").textContent = (serialPort || mcpPaused) ? t.disconnect : t.connect;
    if (mcpPaused) {
      $("connTxt").textContent = t.mcpPill;
    }
    syncSaveButton();
    renderChemLabels();
    renderMaturityBanner();
    renderCounterEditor(true);
  }

  // =========================================================================
  // Fault Bit Definitions per BMS
  // =========================================================================
  const FAULT_BITS = {
    jbd: [
      [0, "Cell OVP"], [1, "Cell UVP"], [2, "Pack OVP"], [3, "Pack UVP"],
      [4, "Chg OTP"], [5, "Chg UTP"], [6, "Dsg OTP"], [7, "Dsg UTP"],
      [8, "Chg OCP"], [9, "Dsg OCP"], [10, "Short Circuit"], [11, "Front-End IC"], [12, "MOS SoftLock"]
    ],
    jk: [
      [0, "Wire Res"], [1, "MOS OTP"], [2, "Cell Count"], [4, "Full Chg"],
      [5, "Pack OVP"], [6, "Chg OCP"], [7, "Chg Short"], [8, "Chg OTP"], [9, "Chg UTP"],
      [10, "CPU Aux"], [11, "Cell UVP"], [12, "Pack UVP"], [13, "Dsg OCP"],
      [14, "Dsg Short"], [15, "Dsg OTP"], [16, "Chg MOS Err"], [17, "Dsg MOS Err"],
      [21, "Batt OTP"], [22, "Temp Sensor"], [27, "Dsg UTP"]
    ],
    ant: [
      [1, "Cell OVP"], [2, "Cell OVP L2"], [3, "Pack OVP"], [4, "Cell UVP"],
      [5, "Cell UVP L2"], [6, "Pack UVP"], [7, "Cell Diff"], [8, "Chg OTP"],
      [9, "Dsg OTP"], [10, "MOS OTP"], [11, "Chg UTP"], [12, "Dsg UTP"],
      [13, "Chg OCP"], [14, "Dsg OCP"], [16, "Short Circuit"],
      [17, "Dsg MOS Off"], [21, "Chg MOS Off"]
    ],
    daly: [
      [48, "Cell OVP L1"], [49, "Cell OVP L2"], [50, "Cell UVP L1"], [51, "Cell UVP L2"],
      [52, "Pack OVP L1"], [53, "Pack OVP L2"], [54, "Pack UVP L1"], [55, "Pack UVP L2"],
      [56, "Chg OTP L1"], [57, "Chg OTP L2"], [58, "Chg UTP L1"], [59, "Chg UTP L2"],
      [60, "Dsg OTP L1"], [61, "Dsg OTP L2"], [62, "Dsg UTP L1"], [63, "Dsg UTP L2"],
      [32, "Chg OCP L1"], [33, "Chg OCP L2"], [34, "Dsg OCP L1"], [35, "Dsg OCP L2"],
      [2, "Short Circuit"], [38, "SoC Low L1"], [39, "SoC Low L2"],
      [40, "Cell Diff L1"], [41, "Cell Diff L2"], [42, "Temp Diff L1"],
      [16, "Chg MOS OTP"], [17, "Dsg MOS OTP"], [24, "AFE Chip Err"]
    ]
  };
  const ANT_WARN_BITS = [
    [0, "Cell Hi Warn"], [1, "Pack Hi Warn"], [2, "Cell Lo Warn"], [3, "Pack Lo Warn"],
    [4, "Cell Diff Warn"], [5, "Chg OT Warn"], [6, "Dsg OT Warn"], [7, "Chg UT Warn"],
    [8, "Dsg UT Warn"], [9, "MOS OT Warn"], [10, "Chg OC Warn"], [11, "Dsg OC Warn"],
    [12, "SoC Low L1"], [23, "Chg MOS On"], [24, "Dsg MOS On"]
  ];

  // Protocol-native per-fault shutdown / protection counter maps
  const ERROR_COUNTERS = {
    jbd: [
      [0, "Short Circuit", "Kurzschluss"],
      [1, "Chg OCP", "Überstrom Laden"],
      [2, "Dsg OCP", "Überstrom Entladen"],
      [3, "Cell OVP", "Zell-Überspannung"],
      [4, "Cell UVP", "Zell-Unterspannung"],
      [5, "Chg OTP", "Übertemp. Laden"],
      [6, "Chg UTP", "Untertemp. Laden"],
      [7, "Dsg OTP", "Übertemp. Entladen"],
      [8, "Dsg UTP", "Untertemp. Entladen"],
      [9, "Pack OVP", "Pack-Überspannung"],
      [10, "Pack UVP", "Pack-Unterspannung"]
    ],
    ant: [
      [0, "Cell OVP", "Zell-Überspannung"],
      [1, "Pack OVP", "Pack-Überspannung"],
      [2, "Cell UVP", "Zell-Unterspannung"],
      [3, "Pack UVP", "Pack-Unterspannung"],
      [4, "Cell Diff", "Zelldifferenz"],
      [5, "Chg OTP", "Übertemp. Laden"],
      [6, "Dsg OTP", "Übertemp. Entladen"],
      [7, "MOS OTP", "MOS-Übertemperatur"],
      [8, "Chg UTP", "Untertemp. Laden"],
      [9, "Dsg UTP", "Untertemp. Entladen"],
      [10, "Chg OCP", "Überstrom Laden"],
      [11, "Dsg OCP", "Überstrom Entladen"],
      [12, "Short Circuit", "Kurzschluss"]
    ]
  };

  // BMS-specific official app terminology for chemistry presets
  const CHEM_LABELS = {
    jbd: {
      titleDe: "JBD Spannungs-Vorlage (EEPROM · kein Typ-Bit)",
      titleEn: "JBD Voltage Template (EEPROM · no type bit)",
      btnsDe: { lion: "Ternär / NCM (3.7V)", lfp: "LiFePO4 (3.2V)", lto: "LTO (2.4V)" },
      btnsEn: { lion: "Ternary / NCM (3.7V)", lfp: "LiFePO4 (3.2V)", lto: "LTO (2.4V)" }
    },
    ant: {
      titleDe: "ANT Batterietyp",
      titleEn: "ANT Battery Type",
      btnsDe: { lion: "Li-Ion (Ternär)", lfp: "LiFePO4", lto: "TILion (LTO)" },
      btnsEn: { lion: "Li-Ion (Ternary)", lfp: "LiFePO4", lto: "TILion (LTO)" }
    },
    daly: {
      titleDe: "Daly Batterietyp",
      titleEn: "Daly Battery Type",
      btnsDe: { lion: "Ternär / Li-ion", lfp: "LiFePO4", lto: "LTO" },
      btnsEn: { lion: "Ternary / Li-ion", lfp: "LiFePO4", lto: "LTO" }
    },
    jk: {
      titleDe: "JK Quick-Presets",
      titleEn: "JK Quick Presets",
      btnsDe: { lion: "LI-ION", lfp: "LiFePO4", lto: "LTO" },
      btnsEn: { lion: "LI-ION", lfp: "LiFePO4", lto: "LTO" }
    }
  };

  // =========================================================================
  // Views & Direct 1-Click Flasher (ESP32-C3-Zero)
  // =========================================================================
  const TARGET_LABEL = "SmartBMS 5-in-1 All-in-One (ESP32-C3-Zero)";
  const TARGET_MANIFEST = "firmware/manifest_c3_zero.json";
  let isFlashing = false;
  let activeView = "flasher";
  let manualFlasherOpen = false;

  function showView(view) {
    activeView = view;
    if (view === "flasher") updateFlasher();
    $("tab-flasher").classList.toggle("hidden", view !== "flasher");
    $("tab-controller").classList.toggle("hidden", view !== "controller");
    $("tab-mitm").classList.toggle("hidden", view !== "mitm");
    const topFlash = $("btnTopFlash");
    if (topFlash) topFlash.classList.toggle("active", view === "flasher" && !!serialPort);
  }

  function updateFlasher() {
    $("flashTargetName").textContent = TARGET_LABEL;
    const noSerial = !("serial" in navigator);
    $("noWebSerialBanner").classList.toggle("hidden", !noSerial);
    $("btnFlashNow").disabled = noSerial || isFlashing;
  }

  // =========================================================================
  // WebSerial Engine
  // =========================================================================
  let serialPort = null;
  let reader = null;
  let writer = null;
  let pollTimer = null;
  let rxBuf = "";
  let state = {
    bms: "jbd", cells: [], v: 0, i: 0, soc: 85, cap: 25, chem: 0,
    tmos: 20, temps: [25, 30], chg: 1, dsg: 1, bal: 0, balsim: 0,
    baltime: 45, balrem: 0, balmask: 0, log: 1, autoprot: 1, jkproto: 0, dalyproto: 0, alarm: 0n, warn: 0n,
    cycles: 42, errcnt: []
  };

  let mitmDevices = [];
  let mitmSelectedIdx = null;
  let isSwitchingMode = false;
  let lastPortInfo = null;
  let uiDirty = false;
  let saveFeedbackTimer = null;
  let fwDetected = false;
  let fwDetectTimer = null;
  let autoRecoveringUsb = false;
  let postFlashGraceUntil = 0;
  let mcpPaused = false;

  if ("serial" in navigator) {
    navigator.serial.addEventListener("disconnect", (e) => {
      const disconnectedPort = e.target || e.port;
      if (!serialPort) return;
      if (disconnectedPort && disconnectedPort !== serialPort) return;
      if (isSwitchingMode || isFlashing) return;
      if (!fwDetected && Date.now() < postFlashGraceUntil) {
        recoverAuthorizedUsb();
        return;
      }
      disconnectSerial();
    });
  }

  function syncSaveButton() {
    const btn = $("btnSaveNvs");
    if (!btn) return;
    const show = !!serialPort && fwDetected && !isSwitchingMode && !isFlashing && state.bms !== "mitm";
    btn.classList.toggle("hidden", !show);
    if (saveFeedbackTimer) return;
    btn.classList.remove("ok");
    btn.classList.toggle("dirty", uiDirty);
    btn.textContent = uiDirty ? I18N[lang].saveNvsDirty : I18N[lang].saveNvs;
  }

  function markUiDirty() {
    uiDirty = true;
    if (saveFeedbackTimer) {
      clearTimeout(saveFeedbackTimer);
      saveFeedbackTimer = null;
    }
    syncSaveButton();
  }

  function syncModeBar(activeMode) {
    const bar = $("modeBar");
    if (!bar) return;
    const connectedWithFw = (!!serialPort && fwDetected) || isSwitchingMode || mcpPaused;
    const topBarEl = $("topBar");
    if (topBarEl) topBarEl.classList.toggle("offline-compact", !connectedWithFw);
    bar.classList.toggle("hidden", !connectedWithFw);
    bar.querySelectorAll(".mode-btn").forEach((b) => {
      b.classList.toggle("active", !manualFlasherOpen && b.dataset.mode === activeMode);
      b.disabled = isSwitchingMode || mcpPaused;
    });
    const topFlash = $("btnTopFlash");
    if (topFlash) {
      topFlash.classList.toggle("hidden", !serialPort || !fwDetected || isSwitchingMode || isFlashing || mcpPaused);
      topFlash.classList.toggle("active", manualFlasherOpen);
    }
    const btnMcp = $("btnMcpMode");
    if (btnMcp) {
      const showMcp = ((!!serialPort && fwDetected) || mcpPaused) && !isSwitchingMode && !isFlashing;
      btnMcp.classList.toggle("hidden", !showMcp);
      btnMcp.classList.toggle("active", mcpPaused);
    }
    const bannerMcp = $("mcpPauseBanner");
    if (bannerMcp) {
      bannerMcp.classList.toggle("hidden", !mcpPaused);
      if (!mcpPaused) bannerMcp.classList.remove("busy");
    }
    $("tab-controller").classList.toggle("mcp-paused-dim", mcpPaused);
    $("tab-mitm").classList.toggle("mcp-paused-dim", mcpPaused);
    syncSaveButton();
  }

  function logLine(txt) {
    ["consoleOut", "mitmOut"].forEach((id) => {
      const out = $(id);
      if (!out) return;
      out.textContent += txt + "\n";
      if (out.textContent.length > 24000) out.textContent = out.textContent.slice(-16000);
      out.scrollTop = out.scrollHeight;
    });
    // Parse MITM scan results: "[0] Name (AA:BB:CC:DD:EE:FF) RSSI: -55" or "0: Name ..."
    if (txt.includes("Scanning for")) { mitmDevices = []; mitmSelectedIdx = null; renderMitmDevices(); }
    const m = txt.match(/^\s*\[?(\d+)\]?[:\s]+(.+?)\s*\(([0-9A-Fa-f:]{17})\)/);
    if (m) {
      mitmDevices.push({ idx: m[1], name: m[2].trim(), mac: m[3] });
      renderMitmDevices();
    }
  }

  function renderMitmDevices() {
    const box = $("mitmDevList");
    if (!box) return;
    if (!mitmDevices.length) {
      box.innerHTML = `<span style="color:var(--muted);font-size:11px;">${I18N[lang].mitmNoDev}</span>`;
      return;
    }
    box.innerHTML = "";
    mitmDevices.forEach((d) => {
      const b = document.createElement("button");
      const isSelected = mitmSelectedIdx === String(d.idx);
      b.className = "btn sm" + (isSelected ? " active" : "");
      b.textContent = (isSelected ? "● " : "") + `[${d.idx}] ${d.name} (${d.mac})`;
      b.addEventListener("click", () => {
        mitmSelectedIdx = String(d.idx);
        renderMitmDevices();
        sendCmd(String(d.idx));
      });
      box.appendChild(b);
    });
  }

  async function sendCmd(cmd) {
    if (!writer) return;
    const trimmed = cmd.trim();
    if (/^(set\s+|chgmos\s+|dsgmos\s+|balmos\s+|autoprot\s+|sim\s+preset\s+)/i.test(trimmed)) {
      markUiDirty();
    } else if (/^sim\s+(save|reset)/i.test(trimmed)) {
      uiDirty = false;
      syncSaveButton();
    }
    try {
      const data = new TextEncoder().encode(trimmed + "\n");
      await writer.write(data);
    } catch (e) {
      if (!isSwitchingMode && !isFlashing) {
        if (!fwDetected && Date.now() < postFlashGraceUntil) {
          recoverAuthorizedUsb();
        } else {
          await disconnectSerial();
        }
      }
    }
  }

  function setConnUI(online, label, switching = false) {
    const pill = $("connPill");
    pill.classList.toggle("online", online && !switching && !mcpPaused);
    pill.classList.toggle("switching", switching && !mcpPaused);
    pill.classList.toggle("mcp", mcpPaused);
    $("connTxt").textContent = label || (online ? "Connected" : "Offline");
    $("btnConnect").textContent = (online || switching || mcpPaused) ? I18N[lang].disconnect : I18N[lang].connect;
    if (!online && !switching && !mcpPaused) syncModeBar("");
  }

  async function enterMcpPause() {
    if (mcpPaused || !serialPort || !fwDetected || isFlashing || isSwitchingMode) return;
    mcpPaused = true;
    manualFlasherOpen = false;
    await closePortQuietly();
    showView(state.bms === "mitm" ? "mitm" : "controller");
    $("mcpPauseMsg").textContent = I18N[lang].mcpPausedBanner;
    $("mcpPauseBanner").classList.remove("busy");
    setConnUI(false, I18N[lang].mcpPill, false);
    syncModeBar(state.bms);
  }

  async function resumeFromMcpPause() {
    if (!mcpPaused || isFlashing || isSwitchingMode) return;
    try {
      let cand = null;
      if ("serial" in navigator) {
        const ports = await navigator.serial.getPorts();
        if (ports.length) {
          if (lastPortInfo && lastPortInfo.usbVendorId) {
            cand = ports.find((p) => {
              const info = p.getInfo ? p.getInfo() : {};
              return info.usbVendorId === lastPortInfo.usbVendorId &&
                     info.usbProductId === lastPortInfo.usbProductId;
            }) || null;
          }
          if (!cand) cand = ports[0];
        }
      }
      if (!cand) {
        cand = await navigator.serial.requestPort();
      }
      mcpPaused = false;
      await openAuthorizedPort(cand);
      syncModeBar(state.bms);
    } catch (_) {
      mcpPaused = true;
      serialPort = null;
      const banner = $("mcpPauseBanner");
      banner.classList.remove("hidden");
      banner.classList.add("busy");
      $("mcpPauseMsg").textContent = I18N[lang].mcpBusyBanner;
      setConnUI(false, I18N[lang].mcpPill, false);
      syncModeBar(state.bms);
    }
  }

  async function openAuthorizedPort(port) {
    serialPort = port;
    fwDetected = false;
    rxBuf = "";
    try { lastPortInfo = port.getInfo ? port.getInfo() : null; } catch (_) {}
    await serialPort.open({ baudRate: 115200 });
    writer = serialPort.writable.getWriter();
    setConnUI(true, "USB 115200");
    readLoop();
    await new Promise((r) => setTimeout(r, 120));
    await sendCmd("api off");
    await sendCmd("json");
    if (pollTimer) clearInterval(pollTimer);
    pollTimer = setInterval(() => sendCmd("json"), 1000);
    if (fwDetectTimer) clearTimeout(fwDetectTimer);
    fwDetectTimer = setTimeout(() => {
      if (serialPort && !fwDetected && !isSwitchingMode && !isFlashing) {
        setConnUI(false, I18N[lang].noFwPill, true);
        showView("flasher");
      }
    }, 4500);
  }

  async function connectSerial() {
    if (!("serial" in navigator)) {
      alert(I18N[lang].noWebSerial);
      return;
    }
    try {
      const port = await navigator.serial.requestPort();
      manualFlasherOpen = false;
      await openAuthorizedPort(port);
    } catch (e) {
      logLine("[USB] " + e.message);
      await disconnectSerial();
    }
  }

  async function closePortQuietly() {
    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    if (fwDetectTimer) { clearTimeout(fwDetectTimer); fwDetectTimer = null; }
    fwDetected = false;
    try { if (reader) { await reader.cancel(); reader.releaseLock(); } } catch (_) {}
    try { if (writer) { writer.releaseLock(); } } catch (_) {}
    try { if (serialPort) { await serialPort.close(); } } catch (_) {}
    reader = null; writer = null; serialPort = null;
  }

  async function disconnectSerial() {
    isSwitchingMode = false;
    autoRecoveringUsb = false;
    postFlashGraceUntil = 0;
    manualFlasherOpen = false;
    mcpPaused = false;
    uiDirty = false;
    await closePortQuietly();
    setConnUI(false, "Offline");
    showView("flasher");
  }

  async function switchDeviceMode(targetMode) {
    const valid = ["jbd", "ant", "jk", "daly", "mitm"];
    if (!serialPort || isSwitchingMode || !valid.includes(targetMode)) return;
    manualFlasherOpen = false;
    if (targetMode === state.bms) {
      syncModeBar(state.bms);
      showView(targetMode === "mitm" ? "mitm" : "controller");
      return;
    }

    isSwitchingMode = true;
    uiDirty = false;
    syncModeBar(targetMode);
    setConnUI(false, `${I18N[lang].switchingTo} ${targetMode.toUpperCase()}...`, true);
    showView(targetMode === "mitm" ? "mitm" : "controller");

    await sendCmd(`mode ${targetMode}`);
    await new Promise((r) => setTimeout(r, 140));
    await closePortQuietly();

    // Poll authorized WebSerial ports while ESP32 USB-CDC re-enumerates (~1.0s)
    for (let attempt = 0; attempt < 16; attempt++) {
      await new Promise((r) => setTimeout(r, attempt === 0 ? 950 : 420));
      if (!isSwitchingMode) return;
      try {
        const ports = await navigator.serial.getPorts();
        if (!ports.length) continue;
        let cand = ports[0];
        if (lastPortInfo && lastPortInfo.usbVendorId) {
          const match = ports.find((p) => {
            const info = p.getInfo ? p.getInfo() : {};
            return info.usbVendorId === lastPortInfo.usbVendorId &&
                   info.usbProductId === lastPortInfo.usbProductId;
          });
          if (match) cand = match;
        }
        await openAuthorizedPort(cand);
        isSwitchingMode = false;
        syncModeBar(targetMode);
        return;
      } catch (_) {
        // Port still rebooting / re-enumerating
      }
    }

    logLine("[USB] Auto-reconnect timed out. Click Connect USB.");
    await disconnectSerial();
  }

  async function recoverAuthorizedUsb() {
    if (autoRecoveringUsb || isSwitchingMode || isFlashing) return;
    autoRecoveringUsb = true;
    await closePortQuietly();
    setConnUI(false, "Reconnecting USB...", true);
    for (let attempt = 0; attempt < 8; attempt++) {
      await new Promise((r) => setTimeout(r, attempt === 0 ? 600 : 400));
      if (!autoRecoveringUsb || isFlashing || isSwitchingMode) return;
      try {
        const ports = await navigator.serial.getPorts();
        if (!ports.length) continue;
        let cand = null;
        if (lastPortInfo && lastPortInfo.usbVendorId) {
          cand = ports.find((p) => {
            const info = p.getInfo ? p.getInfo() : {};
            return info.usbVendorId === lastPortInfo.usbVendorId &&
                   info.usbProductId === lastPortInfo.usbProductId;
          }) || null;
        } else {
          cand = ports[0];
        }
        if (!cand) continue;
        await openAuthorizedPort(cand);
        autoRecoveringUsb = false;
        return;
      } catch (_) {}
    }
    autoRecoveringUsb = false;
    await disconnectSerial();
  }

  async function readLoop() {
    const activePort = serialPort;
    const decoder = new TextDecoder();
    try {
      reader = activePort.readable.getReader();
      while (true) {
        const { value, done } = await reader.read();
        if (done) break;
        rxBuf += decoder.decode(value, { stream: true });
        let nl;
        while ((nl = rxBuf.indexOf("\n")) >= 0) {
          const line = rxBuf.slice(0, nl).replace(/\r$/, "");
          rxBuf = rxBuf.slice(nl + 1);
          const jIdx = line.indexOf("JSON:{");
          if (jIdx >= 0) {
            handleJson(line.slice(jIdx + 5));
          } else if (line.startsWith("API:{")) {
            // Suppress internal machine API mode handover ACKs in WebUI console
          } else if (line.startsWith("MITM_SCAN:{")) {
            try {
              const sc = JSON.parse(line.slice(10));
              if (Array.isArray(sc.devices)) {
                mitmDevices = sc.devices.map((d) => ({ idx: String(d.idx), name: d.name || "Unknown", mac: d.mac }));
                renderMitmDevices();
              }
            } catch (_) {}
          } else {
            const trimmed = line.trim();
            const isPollNoise =
              trimmed.length === 0 ||
              /^(?:[a-z0-9_-]*>\s*)+$/i.test(trimmed) ||
              /^(?:[a-z0-9_-]*>\s*)*json$/i.test(trimmed) ||
              /^json:\s*command not found$/i.test(trimmed);
            if (!isPollNoise) {
              logLine(line);
            }
          }
        }
      }
    } catch (_) {
      // Handled below
    }
    if (serialPort === activePort && !isSwitchingMode && !isFlashing) {
      if (!fwDetected && Date.now() < postFlashGraceUntil) {
        recoverAuthorizedUsb();
      } else {
        disconnectSerial();
      }
    }
  }

  // =========================================================================
  // Direct 1-Click Firmware Flasher (esptool-js) + Auto-Reconnect
  // =========================================================================
  function flashLog(line, raw = false) {
    const out = $("flashLogOut");
    if (!out) return;
    out.textContent += raw ? line : (line + "\n");
    if (out.textContent.length > 16000) out.textContent = out.textContent.slice(-12000);
    out.scrollTop = out.scrollHeight;
  }

  function setFlashProgress(pct, statusTxt, stateClass = "") {
    $("flashProgressWrap").classList.remove("hidden");
    if (statusTxt) $("flashStatusTxt").textContent = statusTxt;
    const clamped = Math.max(0, Math.min(100, Math.round(pct)));
    $("flashPctTxt").textContent = `${clamped} %`;
    const fill = $("flashBarFill");
    fill.style.width = `${clamped}%`;
    fill.classList.toggle("ok", stateClass === "ok");
    fill.classList.toggle("err", stateClass === "err");
  }

  function openFlashConfirmModal() {
    $("flashModalTitle").textContent = I18N[lang].flashModalTitle;
    let body = I18N[lang].flashModalBody.replace("{TARGET}", TARGET_LABEL);
    if ($("chkFlashErase").checked) body += I18N[lang].flashModalEraseNote;
    $("flashModalMsg").className = $("chkFlashErase").checked ? "banner warn" : "banner";
    $("flashModalMsg").textContent = body;
    $("flashModal").classList.remove("hidden");
  }

  function closeFlashModal() {
    $("flashModal").classList.add("hidden");
  }

  async function runDirectFlash(existingPort) {
    if (isFlashing) return;
    if (!("serial" in navigator)) {
      alert(I18N[lang].noWebSerial);
      return;
    }

    let port = existingPort || null;
    if (!port) {
      try {
        // Single browser COM-port picker acts as the 1-step confirmation
        port = await navigator.serial.requestPort();
      } catch (_) {
        return; // User cancelled port picker
      }
    }

    isFlashing = true;
    $("btnFlashNow").disabled = true;
    $("btnConnect").disabled = true;
    $("flashLogOut").textContent = "";
    setFlashProgress(2, I18N[lang].flashStepLoad);

    let transport = null;
    try {
      try { lastPortInfo = port.getInfo ? port.getInfo() : lastPortInfo; } catch (_) {}
      if (serialPort) {
        await closePortQuietly();
      }
      setConnUI(false, "Flashing...", true);

      // 1. Load esptool-js bundle & manifest + firmware binaries in parallel
      const [{ ESPLoader, Transport }, manifestResp] = await Promise.all([
        import("./vendor/esptool-js.bundle.js"),
        fetch(`${TARGET_MANIFEST}?t=${Date.now()}`, { cache: "no-store" })
      ]);
      if (!manifestResp.ok) throw new Error(`Manifest HTTP ${manifestResp.status}`);
      const manifest = await manifestResp.json();
      const build = manifest.builds && manifest.builds[0];
      if (!build || !Array.isArray(build.parts) || !build.parts.length) {
        throw new Error("Invalid firmware manifest");
      }

      const rawParts = await Promise.all(build.parts.map(async (p) => {
        const url = `firmware/${p.path}${p.path.includes("?") ? "&" : "?"}t=${Date.now()}`;
        const r = await fetch(url, { cache: "no-store" });
        if (!r.ok) throw new Error(`Failed loading ${p.path} (${r.status})`);
        const u8 = new Uint8Array(await r.arrayBuffer());
        return { offset: Number(p.offset), u8, name: p.path.split("?")[0] };
      }));

      // 2. Connect ESPLoader (Native USB-JTAG 0x303A:0x1001 runs full 12 Mbps USB at 115200 without port reopen)
      setFlashProgress(8, I18N[lang].flashStepConn);
      const pInfo = port.getInfo ? port.getInfo() : {};
      const isNativeUsbJtag = (pInfo.usbVendorId === 0x303A && pInfo.usbProductId === 0x1001);
      transport = new Transport(port, false);
      const esploader = new ESPLoader({
        transport,
        baudrate: isNativeUsbJtag ? 115200 : 460800,
        romBaudrate: 115200,
        terminal: {
          clean() {},
          writeLine(d) { flashLog(String(d)); },
          write(d) { flashLog(String(d), true); }
        }
      });

      const chipDesc = await esploader.main();
      const expectedChip = String(build.chipFamily || "").toUpperCase(); // "ESP32-C3"
      if (expectedChip && !String(chipDesc).toUpperCase().includes(expectedChip)) {
        throw new Error(
          I18N[lang].flashChipMismatch
            .replace("{ACTUAL}", chipDesc)
            .replace("{EXPECTED}", expectedChip)
        );
      }

      // 3. Prepare binary strings & weighted overall progress (10% -> 96%)
      const totalBytes = rawParts.reduce((acc, p) => acc + p.u8.length, 0) || 1;
      const doneBefore = [];
      let accBytes = 0;
      const fileArray = rawParts.map((p, idx) => {
        doneBefore[idx] = accBytes;
        accBytes += p.u8.length;
        return { data: esploader.ui8ToBstr(p.u8), address: p.offset };
      });

      const eraseAll = !!$("chkFlashErase").checked;
      setFlashProgress(12, I18N[lang].flashStepWrite);
      await esploader.writeFlash({
        fileArray,
        flashSize: "keep",
        flashMode: "keep",
        flashFreq: "keep",
        eraseAll,
        compress: true,
        reportProgress: (fileIdx, written, total) => {
          const partLen = rawParts[fileIdx] ? rawParts[fileIdx].u8.length : total;
          const partFrac = total > 0 ? (written / total) : 0;
          const overall = ((doneBefore[fileIdx] || 0) + partFrac * partLen) / totalBytes;
          const pct = 12 + overall * 84;
          setFlashProgress(pct, `${I18N[lang].flashStepWrite} (${Math.round(overall * 100)} %)`);
        }
      });

      // 4. Hard-reset ESP32-C3 out of bootloader into SPI flash app:
      // Clear RTC_CNTL_FORCE_DOWNLOAD_BOOT bit, then pulse RTS cleanly (no WDT double-reset collision)
      setFlashProgress(98, I18N[lang].flashStepBoot);
      try {
        await esploader.writeReg(0x60008128, 0, 0x1);
      } catch (_) {}
      try {
        await transport.setDTR(false);
        await transport.setRTS(true);
        await new Promise((r) => setTimeout(r, 200));
        await transport.setRTS(false);
        await new Promise((r) => setTimeout(r, 250));
      } catch (_) {}
      try { await transport.disconnect(); } catch (_) {}
      transport = null;

      // Mark flashing finished BEFORE opening normal serial so readLoop's post-flash USB re-enumeration grace window is active!
      isFlashing = false;
      postFlashGraceUntil = Date.now() + 4500;

      // 5. Auto-reconnect WebSerial & wait for live JSON handshake
      let reconnected = false;
      for (let attempt = 0; attempt < 18; attempt++) {
        await new Promise((r) => setTimeout(r, attempt === 0 ? 1500 : 450));
        try {
          const ports = await navigator.serial.getPorts();
          let cand = ports.includes(port) ? port : ports[0];
          if (!cand) continue;
          if (lastPortInfo && lastPortInfo.usbVendorId) {
            const match = ports.find((p) => {
              const info = p.getInfo ? p.getInfo() : {};
              return info.usbVendorId === lastPortInfo.usbVendorId &&
                     info.usbProductId === lastPortInfo.usbProductId;
            });
            if (match) cand = match;
          }
          await openAuthorizedPort(cand);
          reconnected = true;
          break;
        } catch (_) {}
      }

      setFlashProgress(100, reconnected ? "✓ Connected!" : "✓ Flash complete", "ok");
      $("btnFlashNow").disabled = false;
      $("btnConnect").disabled = false;

      if (reconnected) {
        manualFlasherOpen = false;
        setTimeout(() => {
          showView(state.bms === "mitm" ? "mitm" : "controller");
        }, 350);
      } else {
        setConnUI(false, "Offline");
      }
    } catch (err) {
      try { if (transport) await transport.disconnect(); } catch (_) {}
      const msg = (err && err.message) ? err.message : String(err);
      flashLog("\n[ERROR] " + msg);
      setFlashProgress(100, msg, "err");
      isFlashing = false;
      $("btnFlashNow").disabled = false;
      $("btnConnect").disabled = false;
      setConnUI(false, "Offline");
    }
  }

  function parseBigHex(s) {
    try { return BigInt(s || "0x0"); } catch (_) { return 0n; }
  }

  function handleJson(raw) {
    try {
      const d = JSON.parse(raw);
      fwDetected = true;
      if (fwDetectTimer) { clearTimeout(fwDetectTimer); fwDetectTimer = null; }
      if (d.bms === "mitm") {
        const wasNotMitm = state.bms !== "mitm";
        state.bms = "mitm";
        setConnUI(true, `MITM · ${(d.target || "MENU").toUpperCase()}`);
        syncModeBar("mitm");
        $("mitmLogGroup").querySelectorAll("[data-mitm-log]").forEach((x) => {
          x.classList.toggle("active", Number(x.dataset.mitmLog) === Number(d.log));
        });
        if (!manualFlasherOpen && (wasNotMitm || activeView !== "mitm")) showView("mitm");
        return;
      }
      const bmsChanged = state.bms !== d.bms;
      state.bms = d.bms || state.bms;
      state.cells = Array.isArray(d.cells) ? d.cells : [];
      state.v = Number(d.v || 0);
      state.i = Number(d.i || 0);
      state.soc = Number(d.soc ?? 0);
      if (d.cap !== undefined) state.cap = Number(d.cap);
      if (d.chem !== undefined) state.chem = Number(d.chem);
      state.tmos = Number(d.tmos || 25);
      state.temps = Array.isArray(d.temps) ? d.temps : [24];
      state.chg = d.chg ? 1 : 0;
      state.dsg = d.dsg ? 1 : 0;
      state.bal = d.bal ? 1 : 0;
      state.balsim = d.balsim ? 1 : 0;
      if (d.baltime !== undefined) state.baltime = Number(d.baltime);
      state.balrem = Number(d.balrem || 0);
      state.balmask = Number(parseBigHex(d.balmask || "0x0"));
      if (d.log !== undefined) state.log = Number(d.log);
      if (d.autoprot !== undefined) state.autoprot = d.autoprot ? 1 : 0;
      if (d.jkproto !== undefined) state.jkproto = Number(d.jkproto);
      if (d.dalyproto !== undefined) state.dalyproto = Number(d.dalyproto);
      if (d.name !== undefined) state.name = String(d.name);
      state.alarm = parseBigHex(d.alarm);
      state.warn = parseBigHex(d.warn);
      if (d.cycles !== undefined) state.cycles = Number(d.cycles);
      state.errcnt = Array.isArray(d.errcnt) ? d.errcnt.map(Number) : [];

      const statusTag = state.bms === "daly" ? " · BETA" : "";
      setConnUI(true, `${state.bms.toUpperCase()} · ${state.cells.length}S${statusTag}`);
      syncModeBar(state.bms);
      if (!manualFlasherOpen && activeView !== "controller") showView("controller");
      renderTelemetry(bmsChanged);
    } catch (_) {}
  }

  // =========================================================================
  // UI Rendering
  // =========================================================================
  function renderTelemetry(rebuildFaults) {
    $("kpiV").textContent = `${state.v.toFixed(2)} V`;
    $("kpiI").textContent = `${state.i.toFixed(1)} A`;
    $("kpiW").textContent = `${(state.v * state.i).toFixed(0)} W`;
    $("kpiSoc").textContent = `${state.soc} %`;

    const cells = state.cells;
    let minV = 99999, maxV = 0, sumV = 0;
    cells.forEach((mv) => { if (mv < minV) minV = mv; if (mv > maxV) maxV = mv; sumV += mv; });
    const delta = cells.length ? (maxV - minV) : 0;
    const avgCellV = cells.length ? (sumV / cells.length / 1000) : 3.95;
    $("kpiDelta").textContent = `${delta} mV`;
    $("cellSummary").textContent = cells.length
      ? `Min ${(minV / 1000).toFixed(3)} V · Max ${(maxV / 1000).toFixed(3)} V · Δ ${delta} mV`
      : "—";

    if (document.activeElement !== $("slVcell") && document.activeElement !== $("inVcell") && cells.length) {
      $("slVcell").value = avgCellV.toFixed(2);
      $("inVcell").value = avgCellV.toFixed(2);
    }
    if (document.activeElement !== $("inDiff") && cells.length) {
      $("inDiff").value = delta;
    }
    if (document.activeElement !== $("slCurr") && document.activeElement !== $("inCurr")) {
      $("slCurr").value = state.i;
      $("inCurr").value = state.i.toFixed(1);
    }
    if (document.activeElement !== $("slSoc") && document.activeElement !== $("inSoc")) {
      $("slSoc").value = state.soc;
      $("inSoc").value = state.soc;
    }
    if (document.activeElement !== $("inCells") && cells.length) $("inCells").value = cells.length;
    if (document.activeElement !== $("inCap") && state.cap > 0) $("inCap").value = Math.round(state.cap * 10) / 10;
    if (document.activeElement !== $("inNtcNum")) $("inNtcNum").value = state.temps.length;
    if (document.activeElement !== $("inTmos")) $("inTmos").value = Math.round(state.tmos);
    renderNtcInputs();

    const chemMap = ["lion", "lfp", "lto"];
    renderChemLabels();
    document.querySelectorAll("[data-simpreset]").forEach((btn) => {
      btn.classList.toggle("active", btn.dataset.simpreset === chemMap[state.chem]);
    });

    $("swChg").classList.toggle("on", !!state.chg);
    $("swChg").textContent = `Charge MOS: ${state.chg ? "ON" : "OFF"}`;
    $("swDsg").classList.toggle("on", !!state.dsg);
    $("swDsg").textContent = `Discharge MOS: ${state.dsg ? "ON" : "OFF"}`;
    $("swBal").classList.toggle("on", !!state.bal);
    $("swBal").textContent = `Balance MOS: ${state.bal ? "ON" : "OFF"}`;
    if ($("chkAutoProt")) $("chkAutoProt").checked = !!state.autoprot;
    if ($("chkBalSim")) $("chkBalSim").checked = !!state.balsim;
    if ($("lblBalSim")) {
      const baseLbl = I18N[lang].preDrift;
      $("lblBalSim").textContent = (state.balsim && state.balrem > 0) ? `${baseLbl} (${state.balrem}s)` : baseLbl;
    }

    document.querySelectorAll("[data-log-lvl]").forEach((btn) => {
      btn.classList.toggle("active", Number(btn.dataset.logLvl) === Number(state.log));
    });

    // Render cells
    const cg = $("cellsGrid");
    cg.innerHTML = "";
    cells.forEach((mv, idx) => {
      const vminBar = state.chem === 1 ? 2500 : state.chem === 2 ? 1800 : 2800;
      const vmaxBar = state.chem === 1 ? 3650 : state.chem === 2 ? 2800 : 4200;
      const pct = Math.max(0, Math.min(100, ((mv - vminBar) / (vmaxBar - vminBar)) * 100));
      const isBal = !!state.balsim && (((state.balmask >>> idx) & 1) === 1);
      const box = document.createElement("div");
      box.className = "cell-box" + (isBal ? " bal" : "") + (mv === minV && delta > 5 ? " min" : "") + (mv === maxV && delta > 5 ? " max" : "");
      box.innerHTML = `<div class="cell-top"><span>C${String(idx + 1).padStart(2, "0")}</span>${isBal ? '<span class="bal-tag">BAL</span>' : `<span>${mv}</span>`}</div>` +
                      `<div class="cell-v">${(mv / 1000).toFixed(3)} V</div>` +
                      `<div class="cell-bar"><div style="width:${pct.toFixed(0)}%"></div></div>`;
      box.addEventListener("click", () => {
        const inp = prompt(`${I18N[lang].editCellPrompt} ${idx + 1}:`, (mv / 1000).toFixed(3));
        if (!inp) return;
        const v = parseFloat(inp.replace(",", "."));
        if (!isNaN(v) && v >= 2.0 && v <= 4.5) {
          sendCmd(`set cell ${idx + 1} ${v.toFixed(3)}`);
          setTimeout(() => sendCmd("json"), 150);
        }
      });
      cg.appendChild(box);
    });

    if (rebuildFaults || $("faultGrid").children.length === 0) buildFaultMatrix();
    updateFaultHighlights();
    renderMaturityBanner();
    renderCounterEditor(rebuildFaults);
  }

  function renderMaturityBanner() {
    const el = $("bmsMaturityBanner");
    if (!el) return;
    if (state.bms === "daly") {
      el.className = "banner warn";
      el.textContent = I18N[lang].dalyBetaBanner;
    } else {
      el.className = "banner hidden";
      el.textContent = "";
    }
  }

  function renderChemLabels() {
    const cfg = CHEM_LABELS[state.bms] || CHEM_LABELS.jbd;
    const jpBox = $("jkProtoBox");
    if (jpBox) {
      jpBox.style.display = state.bms === "jk" ? "" : "none";
      jpBox.querySelectorAll("[data-jkproto]").forEach((b) => {
        b.classList.toggle("active", Number(b.dataset.jkproto) === Number(state.jkproto));
      });
    }
    const dpBox = $("dalyProtoBox");
    if (dpBox) {
      dpBox.style.display = state.bms === "daly" ? "" : "none";
      dpBox.querySelectorAll("[data-dalyproto]").forEach((b) => {
        b.classList.toggle("active", Number(b.dataset.dalyproto) === Number(state.dalyproto));
      });
    }
    const titleEl = $("lblChemPresets");
    if (titleEl) {
      titleEl.textContent = "Chemistry";
    }
    const btns = lang === "de" ? cfg.btnsDe : cfg.btnsEn;
    document.querySelectorAll("[data-simpreset]").forEach((btn) => {
      const k = btn.dataset.simpreset;
      if (btns[k]) btn.textContent = btns[k];
    });
  }

  function renderCounterEditor(forceRebuild) {
    const grid = $("errCntGrid");
    if (!grid) return;

    if (document.activeElement !== $("inCycles")) {
      $("inCycles").value = Math.max(0, Math.min(65535, Math.round(state.cycles ?? 42)));
    }

    const isAnt = state.bms === "ant";
    $("antChgCntWrap").classList.toggle("hidden", !isAnt);
    if (isAnt && document.activeElement !== $("inAntChgCnt")) {
      $("inAntChgCnt").value = Math.max(0, Math.min(65535, Math.round(state.errcnt[13] ?? 42)));
    }

    const defs = ERROR_COUNTERS[state.bms] || null;
    $("errCntSection").classList.toggle("hidden", !defs);
    $("btnZeroErrCnt").classList.toggle("hidden", !defs);
    $("errCntNote").classList.toggle("hidden", !!defs);

    if (!defs) {
      $("errCntNote").textContent = I18N[lang].cntOnlyCyclesNote.replace("{BMS}", (state.bms || "BMS").toUpperCase());
      grid.innerHTML = "";
      return;
    }

    if (forceRebuild || grid.dataset.bms !== state.bms || grid.dataset.lang !== lang || grid.children.length !== defs.length) {
      grid.innerHTML = "";
      grid.dataset.bms = state.bms;
      grid.dataset.lang = lang;
      defs.forEach(([idx, lblEn, lblDe]) => {
        const val = Math.max(0, Math.min(65535, Math.round(state.errcnt[idx] ?? 0)));
        const wrap = document.createElement("div");
        wrap.className = "cnt-field" + (val > 0 ? " nonzero" : "");
        wrap.dataset.cntIdx = String(idx);

        const lbl = document.createElement("label");
        const txt = lang === "de" ? lblDe : lblEn;
        lbl.textContent = `[${idx}] ${txt}`;
        lbl.title = `[${idx}] ${txt}`;

        const inp = document.createElement("input");
        inp.type = "number";
        inp.min = "0";
        inp.max = "65535";
        inp.step = "1";
        inp.value = String(val);
        inp.addEventListener("change", () => {
          const v = Math.max(0, Math.min(65535, parseInt(inp.value, 10) || 0));
          inp.value = String(v);
          state.errcnt[idx] = v;
          wrap.classList.toggle("nonzero", v > 0);
          sendCmd(`set errcnt ${idx} ${v}`);
          setTimeout(() => sendCmd("json"), 150);
        });

        wrap.appendChild(lbl);
        wrap.appendChild(inp);
        grid.appendChild(wrap);
      });
    } else {
      defs.forEach(([idx]) => {
        const wrap = grid.querySelector(`[data-cnt-idx="${idx}"]`);
        if (!wrap) return;
        const inp = wrap.querySelector("input");
        const val = Math.max(0, Math.min(65535, Math.round(state.errcnt[idx] ?? 0)));
        if (document.activeElement !== inp) {
          inp.value = String(val);
        }
        wrap.classList.toggle("nonzero", val > 0);
      });
    }
  }

  function renderNtcInputs() {
    const grid = $("ntcGrid");
    if (!grid) return;
    if (grid.contains(document.activeElement)) return;
    grid.innerHTML = "";
    const count = Math.max(0, Math.min(8, state.temps.length));
    for (let i = 0; i < count; i++) {
      const wrap = document.createElement("div");
      wrap.className = "temp-field";
      const lbl = document.createElement("label");
      lbl.textContent = `NTC ${i + 1}`;
      const inp = document.createElement("input");
      inp.type = "number"; inp.min = "-20"; inp.max = "110";
      inp.value = Math.round(state.temps[i] ?? 24);
      inp.addEventListener("change", () => {
        sendCmd(`set temp t${i + 1} ${inp.value}`);
        setTimeout(() => sendCmd("json"), 150);
      });
      const unit = document.createElement("span");
      unit.className = "unit";
      unit.textContent = "°C";
      wrap.appendChild(lbl);
      wrap.appendChild(inp);
      wrap.appendChild(unit);
      grid.appendChild(wrap);
    }
  }

  function buildFaultMatrix() {
    const fg = $("faultGrid");
    fg.innerHTML = "";
    (FAULT_BITS[state.bms] || FAULT_BITS.jbd).forEach(([bit, label]) => {
      const b = document.createElement("button");
      b.className = "fault-pill";
      b.dataset.kind = "alarm";
      b.dataset.bit = bit;
      b.textContent = `[${bit}] ${label}`;
      b.addEventListener("click", () => {
        const mask = 1n << BigInt(bit);
        const cur = (state.alarm & mask) !== 0n;
        state.alarm = cur ? (state.alarm & ~mask) : (state.alarm | mask);
        updateFaultHighlights();
        sendCmd(`bit alarm ${bit} ${cur ? 0 : 1}`);
        setTimeout(() => sendCmd("json"), 120);
      });
      fg.appendChild(b);
    });

    const isAnt = state.bms === "ant";
    $("warnWrap").classList.toggle("hidden", !isAnt);
    if (isAnt) {
      const wg = $("warnGrid");
      wg.innerHTML = "";
      ANT_WARN_BITS.forEach(([bit, label]) => {
        const b = document.createElement("button");
        b.className = "fault-pill warn";
        b.dataset.kind = "warn";
        b.dataset.bit = bit;
        b.textContent = `[${bit}] ${label}`;
        b.addEventListener("click", () => {
          const mask = 1n << BigInt(bit);
          const cur = (state.warn & mask) !== 0n;
          state.warn = cur ? (state.warn & ~mask) : (state.warn | mask);
          updateFaultHighlights();
          sendCmd(`bit warn ${bit} ${cur ? 0 : 1}`);
          setTimeout(() => sendCmd("json"), 120);
        });
        wg.appendChild(b);
      });
    }
  }

  function updateFaultHighlights() {
    document.querySelectorAll(".fault-pill[data-kind='alarm']").forEach((el) => {
      const on = ((state.alarm >> BigInt(el.dataset.bit)) & 1n) !== 0n;
      el.classList.toggle("active", on);
    });
    document.querySelectorAll(".fault-pill[data-kind='warn']").forEach((el) => {
      const on = ((state.warn >> BigInt(el.dataset.bit)) & 1n) !== 0n;
      el.classList.toggle("active", on);
    });
  }

  // =========================================================================
  // Event Bindings
  // =========================================================================
  $("btnConnect").addEventListener("click", () => (serialPort || mcpPaused) ? disconnectSerial() : connectSerial());
  $("btnMcpMode").addEventListener("click", () => mcpPaused ? resumeFromMcpPause() : enterMcpPause());
  $("btnMcpResume").addEventListener("click", () => resumeFromMcpPause());
  $("btnTopFlash").addEventListener("click", () => {
    if (!serialPort || isFlashing) return;
    manualFlasherOpen = !manualFlasherOpen;
    syncModeBar(state.bms);
    showView(manualFlasherOpen ? "flasher" : (state.bms === "mitm" ? "mitm" : "controller"));
  });
  $("btnLang").addEventListener("click", () => { lang = lang === "de" ? "en" : "de"; applyLang(); });
  $("btnSaveNvs").addEventListener("click", async () => {
    if (!serialPort || state.bms === "mitm") return;
    await sendCmd("sim save");
    uiDirty = false;
    const btn = $("btnSaveNvs");
    btn.classList.remove("dirty");
    btn.classList.add("ok");
    btn.textContent = I18N[lang].saveNvsDone;
    if (saveFeedbackTimer) clearTimeout(saveFeedbackTimer);
    saveFeedbackTimer = setTimeout(() => {
      saveFeedbackTimer = null;
      syncSaveButton();
    }, 2000);
  });
  $("btnClearFaults").addEventListener("click", () => { sendCmd("bit clear"); setTimeout(() => sendCmd("json"), 120); });
  $("chkAutoProt").addEventListener("change", (e) => {
    const on = e.target.checked ? 1 : 0;
    state.autoprot = on;
    sendCmd(`autoprot ${on ? "on" : "off"}`);
    setTimeout(() => sendCmd("json"), 120);
  });
  $("chkBalSim").addEventListener("change", (e) => {
    const on = e.target.checked;
    state.balsim = on ? 1 : 0;
    sendCmd(on ? "balsim start" : "balsim off");
    setTimeout(() => sendCmd("json"), 150);
  });
  $("btnClearLog").addEventListener("click", () => { $("consoleOut").textContent = ""; });
  document.querySelectorAll("[data-jkproto]").forEach((b) => {
    b.addEventListener("click", () => {
      const p = Number(b.dataset.jkproto);
      const arg = p === 1 ? "legacy" : "modern";
      state.jkproto = p;
      document.querySelectorAll("[data-jkproto]").forEach((x) => x.classList.toggle("active", x === b));
      sendCmd(`set jkproto ${arg}`);
      setTimeout(() => sendCmd("json"), 150);
    });
  });

  document.querySelectorAll("[data-dalyproto]").forEach((b) => {
    b.addEventListener("click", () => {
      const p = Number(b.dataset.dalyproto);
      const arg = p === 1 ? "modbus" : p === 2 ? "classic" : "auto";
      state.dalyproto = p;
      document.querySelectorAll("[data-dalyproto]").forEach((x) => x.classList.toggle("active", x === b));
      sendCmd(`set dalyproto ${arg}`);
      setTimeout(() => sendCmd("json"), 150);
    });
  });
  $("slVcell").addEventListener("input", (e) => { $("inVcell").value = Number(e.target.value).toFixed(2); });
  $("slVcell").addEventListener("change", (e) => {
    const v = Number(e.target.value).toFixed(3);
    $("inVcell").value = Number(v).toFixed(2);
    sendCmd(`set vcell ${v}`); setTimeout(() => sendCmd("json"), 150);
  });
  $("inVcell").addEventListener("change", (e) => {
    const v = Math.max(1.5, Math.min(4.5, parseFloat(String(e.target.value).replace(",", ".")) || 3.95));
    $("slVcell").value = v.toFixed(2); $("inVcell").value = v.toFixed(2);
    sendCmd(`set vcell ${v.toFixed(3)}`); setTimeout(() => sendCmd("json"), 150);
  });

  $("inDiff").addEventListener("change", (e) => {
    const mv = Math.max(0, Math.min(1500, parseInt(e.target.value, 10) || 0));
    $("inDiff").value = mv;
    sendCmd(`set celldiff ${mv}`); setTimeout(() => sendCmd("json"), 150);
  });

  $("slCurr").addEventListener("input", (e) => { $("inCurr").value = Number(e.target.value).toFixed(1); });
  $("slCurr").addEventListener("change", (e) => {
    const a = Number(e.target.value).toFixed(1);
    $("inCurr").value = a;
    sendCmd(`set current ${a}`); setTimeout(() => sendCmd("json"), 150);
  });
  $("inCurr").addEventListener("change", (e) => {
    const a = Math.max(-500, Math.min(500, parseFloat(String(e.target.value).replace(",", ".")) || 0));
    $("slCurr").value = Math.max(-150, Math.min(150, a)); $("inCurr").value = a.toFixed(1);
    sendCmd(`set current ${a.toFixed(1)}`); setTimeout(() => sendCmd("json"), 150);
  });

  $("slSoc").addEventListener("input", (e) => { $("inSoc").value = e.target.value; });
  $("slSoc").addEventListener("change", (e) => {
    $("inSoc").value = e.target.value;
    sendCmd(`set soc ${e.target.value}`); setTimeout(() => sendCmd("json"), 150);
  });
  $("inSoc").addEventListener("change", (e) => {
    const s = Math.max(0, Math.min(100, parseInt(e.target.value, 10) || 0));
    $("slSoc").value = s; $("inSoc").value = s;
    sendCmd(`set soc ${s}`); setTimeout(() => sendCmd("json"), 150);
  });

  let ntcTimer = null;
  function applyNtcCount(rawVal) {
    const n = Math.max(0, Math.min(8, parseInt(rawVal, 10) || 0));
    sendCmd(`set tempnum ${n}`);
    while (state.temps.length < n) state.temps.push(24 + (state.temps.length % 5));
    state.temps.length = n;
    renderNtcInputs();
    setTimeout(() => sendCmd("json"), 150);
  }
  $("inCells").addEventListener("change", (e) => { sendCmd(`set cellstring ${e.target.value}`); setTimeout(() => sendCmd("json"), 150); });
  $("inCap").addEventListener("change", (e) => { sendCmd(`set capacity ${e.target.value}`); setTimeout(() => sendCmd("json"), 150); });
  $("inNtcNum").addEventListener("input", (e) => {
    clearTimeout(ntcTimer);
    if (e.target.value === "") return;
    ntcTimer = setTimeout(() => applyNtcCount(e.target.value), 180);
  });
  $("inNtcNum").addEventListener("change", (e) => {
    clearTimeout(ntcTimer);
    applyNtcCount(e.target.value);
  });
  $("inTmos").addEventListener("change", (e) => { sendCmd(`set temp mos ${e.target.value}`); setTimeout(() => sendCmd("json"), 150); });

  $("inCycles").addEventListener("change", (e) => {
    const v = Math.max(0, Math.min(65535, parseInt(e.target.value, 10) || 0));
    e.target.value = v;
    state.cycles = v;
    sendCmd(`set cycles ${v}`);
    setTimeout(() => sendCmd("json"), 150);
  });
  $("inAntChgCnt").addEventListener("change", (e) => {
    const v = Math.max(0, Math.min(65535, parseInt(e.target.value, 10) || 0));
    e.target.value = v;
    state.errcnt[13] = v;
    sendCmd(`set errcnt 13 ${v}`);
    setTimeout(() => sendCmd("json"), 150);
  });
  $("btnZeroErrCnt").addEventListener("click", () => {
    const maxFaultIdx = state.bms === "ant" ? 13 : 11;
    for (let i = 0; i < maxFaultIdx; i++) state.errcnt[i] = 0;
    renderCounterEditor(false);
    sendCmd("set errcnt clear");
    setTimeout(() => sendCmd("json"), 150);
  });
  function openResetModal() {
    const bmsName = (state.bms || "jbd").toUpperCase();
    $("resetModalTitle").textContent = `${I18N[lang].resetModalTitle} (${bmsName})?`;
    $("resetModalMsg").textContent = I18N[lang].resetModalBody.replace("{BMS}", bmsName);
    $("resetModal").classList.remove("hidden");
  }

  function closeResetModal() {
    $("resetModal").classList.add("hidden");
  }

  function executeSimReset(resetAll) {
    closeResetModal();
    document.querySelectorAll("[data-simpreset]").forEach((x) => x.classList.toggle("active", x.dataset.simpreset === "lion"));
    sendCmd(resetAll ? "sim reset all" : "sim reset");
    const btn = $("btnSimReset");
    const origTxt = I18N[lang].simReset;
    btn.textContent = I18N[lang].resetDoneToast;
    btn.classList.remove("danger");
    btn.classList.add("ok");
    setTimeout(() => {
      btn.classList.remove("ok");
      btn.classList.add("danger");
      btn.textContent = I18N[lang].simReset || origTxt;
    }, 2200);
    setTimeout(() => sendCmd("json"), 250);
  }

  $("btnSimReset").addEventListener("click", openResetModal);
  $("btnResetCancel").addEventListener("click", closeResetModal);
  $("btnResetConfirm").addEventListener("click", () => executeSimReset(false));
  $("btnResetAllConfirm").addEventListener("click", () => executeSimReset(true));
  $("resetModal").addEventListener("click", (e) => { if (e.target === $("resetModal")) closeResetModal(); });

  $("btnFlashNow").addEventListener("click", () => {
    if (isFlashing) return;
    if (serialPort && fwDetected) openFlashConfirmModal();
    else runDirectFlash(serialPort || null);
  });
  $("btnFlashCancel").addEventListener("click", closeFlashModal);
  $("btnFlashConfirm").addEventListener("click", () => {
    const activePort = serialPort;
    closeFlashModal();
    runDirectFlash(activePort);
  });
  $("flashModal").addEventListener("click", (e) => { if (e.target === $("flashModal")) closeFlashModal(); });

  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") {
      if (!$("resetModal").classList.contains("hidden")) closeResetModal();
      if (!$("flashModal").classList.contains("hidden")) closeFlashModal();
    }
  });
  document.querySelectorAll("[data-simpreset]").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll("[data-simpreset]").forEach((x) => x.classList.remove("active"));
      btn.classList.add("active");
      sendCmd(`sim preset ${btn.dataset.simpreset}`);
      setTimeout(() => sendCmd("json"), 250);
    });
  });

  $("swChg").addEventListener("click", () => { sendCmd(`chgmos ${state.chg ? "off" : "on"}`); setTimeout(() => sendCmd("json"), 150); });
  $("swDsg").addEventListener("click", () => { sendCmd(`dsgmos ${state.dsg ? "off" : "on"}`); setTimeout(() => sendCmd("json"), 150); });
  $("swBal").addEventListener("click", () => { sendCmd(`balmos ${state.bal ? "off" : "on"}`); setTimeout(() => sendCmd("json"), 150); });

  document.querySelectorAll("[data-cli]").forEach((btn) => {
    btn.addEventListener("click", () => {
      if (btn.dataset.logLvl !== undefined) {
        state.log = Number(btn.dataset.logLvl);
        document.querySelectorAll("[data-log-lvl]").forEach((x) => x.classList.toggle("active", x === btn));
      } else if (btn.dataset.cli === "status") {
        btn.classList.add("active");
        setTimeout(() => btn.classList.remove("active"), 350);
      }
      sendCmd(btn.dataset.cli);
    });
  });
  $("btnClearLog").addEventListener("click", () => {
    $("btnClearLog").classList.add("active");
    setTimeout(() => $("btnClearLog").classList.remove("active"), 250);
  });

  $("modeBar").addEventListener("click", (e) => {
    const btn = e.target.closest("[data-mode]");
    if (!btn) return;
    switchDeviceMode(btn.dataset.mode);
  });

  function tryInterceptModeCli(rawCmd) {
    const m = rawCmd.trim().toLowerCase().match(/^mode\s+(jbd|ant|jk|daly|mitm)$/);
    if (m) {
      switchDeviceMode(m[1]);
      return true;
    }
    return false;
  }

  $("btnSendCli").addEventListener("click", () => {
    const v = $("consoleIn").value.trim();
    if (!v) return;
    logLine("> " + v);
    $("consoleIn").value = "";
    if (!tryInterceptModeCli(v)) sendCmd(v);
  });
  $("consoleIn").addEventListener("keydown", (e) => { if (e.key === "Enter") $("btnSendCli").click(); });

  // MITM Sniffer Controls
  document.querySelectorAll("[data-mitm-type]").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll("[data-mitm-type]").forEach((x) => x.classList.toggle("active", x === btn));
      mitmDevices = []; mitmSelectedIdx = null; renderMitmDevices();
      sendCmd(btn.dataset.mitmType);
    });
  });
  $("btnMitmRescan").addEventListener("click", () => { mitmDevices = []; mitmSelectedIdx = null; renderMitmDevices(); sendCmd("r"); });
  $("btnMitmHelp").addEventListener("click", () => sendCmd("help"));
  $("btnMitmReboot").addEventListener("click", () => { mitmDevices = []; mitmSelectedIdx = null; renderMitmDevices(); sendCmd("reboot"); });
  $("btnMitmClear").addEventListener("click", () => { $("mitmOut").textContent = ""; });
  $("mitmLogGroup").addEventListener("click", (e) => {
    const b = e.target.closest("[data-mitm-log]");
    if (!b) return;
    $("mitmLogGroup").querySelectorAll("[data-mitm-log]").forEach((x) => x.classList.toggle("active", x === b));
    sendCmd(`log ${b.dataset.mitmLog}`);
  });
  $("btnMitmSend").addEventListener("click", () => {
    const v = $("mitmIn").value.trim();
    if (!v) return;
    logLine("> " + v);
    $("mitmIn").value = "";
    if (!tryInterceptModeCli(v)) sendCmd(v);
  });
  $("mitmIn").addEventListener("keydown", (e) => { if (e.key === "Enter") $("btnMitmSend").click(); });

  applyLang();
  updateFlasher();
  buildFaultMatrix();
  renderCounterEditor(true);
  renderNtcInputs();
})();
