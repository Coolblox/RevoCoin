(() => {
  'use strict';

  const ATOMS_PER_RVC = 100000000;
  const HALVING_INTERVAL = 210000;
  const INITIAL_SUBSIDY = 50 * ATOMS_PER_RVC;
  const MAX_SUPPLY = 21000000 * ATOMS_PER_RVC;
  const COINBASE_MATURITY = 100;
  const ERA_COUNT = 33;
  const MAX_HEIGHT = ERA_COUNT * HALVING_INTERVAL - 1;
  const KNOWN_GENESIS = '00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0';
  const BASE58_ALPHABET = '123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz';
  const MODE_LABELS = {
    public: 'Public relay',
    'read-only': 'Read-only',
    writable: 'Writable (local)',
  };

  const config = window.REVOCOIN_SITE ?? {};
  const params = new URLSearchParams(window.location.search);
  const queryRelay = params.get('relay');
  const requestedRelay = (queryRelay || config.relay || '').trim();
  const relay = normalizeRelay(requestedRelay);
  const rejectedRelay = Boolean(requestedRelay) && !relay;

  let liveStatus = null;
  const eraRows = [];
  const eraBars = [];

  const byId = (id) => document.getElementById(id);

  function normalizeRelay(value) {
    if (typeof value !== 'string') return '';
    let url;
    try {
      url = new URL(value.trim());
    } catch {
      return '';
    }
    if (url.username || url.password) return '';
    if (url.protocol === 'https:') return url.origin;
    const local = url.hostname === '127.0.0.1' || url.hostname === 'localhost' || url.hostname === '[::1]';
    return url.protocol === 'http:' && local ? url.origin : '';
  }

  function setText(id, value) {
    const element = byId(id);
    if (element) element.textContent = value;
  }

  function formatCount(value) {
    const number = Number(value);
    return Number.isFinite(number) ? number.toLocaleString('en-US') : '—';
  }

  function formatRvc(atoms) {
    const amount = Number(atoms) / ATOMS_PER_RVC;
    if (!Number.isFinite(amount)) return '—';
    return amount.toLocaleString('en-US', { maximumFractionDigits: 8 });
  }

  function formatShare(ratio) {
    if (!Number.isFinite(ratio)) return '—';
    const percent = ratio * 100;
    if (percent === 0) return '0%';
    if (percent < 0.0001) return `${percent.toPrecision(2)}%`;
    if (percent < 0.01) return `${percent.toFixed(4)}%`;
    if (percent < 1) return `${percent.toFixed(3)}%`;
    if (percent < 10) return `${percent.toFixed(2)}%`;
    return `${percent.toFixed(1)}%`;
  }

  function compactPercent(share) {
    const percent = share * 100;
    if (percent >= 1) return `${Number(percent.toFixed(percent >= 10 ? 1 : 2))}%`;
    if (percent >= 0.1) return `${Number(percent.toFixed(2))}%`;
    return `${percent.toFixed(3)}%`;
  }

  // The same floor division as src/core.js: subsidy(height).
  function subsidyAt(height) {
    const halvings = Math.floor(height / HALVING_INTERVAL);
    if (halvings >= 63) return 0;
    return Math.floor(INITIAL_SUBSIDY / 2 ** halvings);
  }

  // Exact cumulative issuance from block 1 through `height`.  Genesis block 0
  // pays a zero output, so its nominal subsidy is never counted as supply.
  function cumulativeAt(height) {
    if (!Number.isFinite(height) || height <= 0) return 0;
    const era = Math.floor(height / HALVING_INTERVAL);
    let total = 0;
    for (let index = 0; index < era; index += 1) {
      // Genesis block 0 pays nothing, so era 0 has one fewer paying block.
      const count = index === 0 ? HALVING_INTERVAL - 1 : HALVING_INTERVAL;
      total += subsidyAt(index * HALVING_INTERVAL) * count;
    }
    const start = era * HALVING_INTERVAL;
    const first = start === 0 ? 1 : start;
    total += (height - first + 1) * subsidyAt(height);
    return total;
  }

  function eraIssuance(era) {
    const start = era * HALVING_INTERVAL;
    const end = start + HALVING_INTERVAL - 1;
    const before = era === 0 ? 0 : cumulativeAt(start - 1);
    return cumulativeAt(end) - before;
  }

  async function fetchJson(url, timeoutMs = 15000) {
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), timeoutMs);
    try {
      const response = await fetch(url, { cache: 'no-store', signal: controller.signal });
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      return await response.json();
    } finally {
      clearTimeout(timeout);
    }
  }

  // -------------------------------------------------------------------------
  // Copy buttons: any [data-copy-target="element-id"] copies that element.
  // -------------------------------------------------------------------------
  document.addEventListener('click', async (event) => {
    const button = event.target instanceof Element ? event.target.closest('[data-copy-target]') : null;
    if (!button) return;
    const source = byId(button.dataset.copyTarget || '');
    if (!source) return;
    const isField = source instanceof HTMLInputElement || source instanceof HTMLTextAreaElement;
    const text = (isField ? source.value : source.textContent || '').trim();
    if (!text) return;
    const original = button.textContent;
    try {
      await navigator.clipboard.writeText(text);
      button.textContent = 'Copied';
      button.classList.add('is-copied');
    } catch {
      button.textContent = 'Copy failed';
    }
    setTimeout(() => {
      button.textContent = original;
      button.classList.remove('is-copied');
    }, 1600);
  });

  // -------------------------------------------------------------------------
  // Live status panel.
  // -------------------------------------------------------------------------
  const supplyChart = byId('supply-chart');
  if (supplyChart) drawSupplySchedule();

  function drawSupplySchedule() {
    const svg = byId('supply-chart');
    const line = byId('chart-line');
    const area = byId('chart-area');
    if (!svg || !line || !area) return;
    const pad = { left: 40, right: 12, top: 12, bottom: 24 };
    const width = 340;
    const height = 150;
    const plotWidth = width - pad.left - pad.right;
    const plotHeight = height - pad.top - pad.bottom;
    const baseY = pad.top + plotHeight;
    const maxHeight = ERA_COUNT * HALVING_INTERVAL;
    const x = (blockHeight) => pad.left + (Math.min(Math.max(blockHeight, 0), maxHeight) / maxHeight) * plotWidth;
    const y = (atoms) => baseY - (Math.min(Math.max(atoms, 0), MAX_SUPPLY) / MAX_SUPPLY) * plotHeight;
    const points = [];
    for (let era = 0; era <= ERA_COUNT; era += 1) {
      points.push([era * HALVING_INTERVAL, cumulativeAt(era * HALVING_INTERVAL)]);
    }
    const path = points
      .map(([blockHeight, atoms], index) => `${index === 0 ? 'M' : 'L'}${x(blockHeight).toFixed(2)} ${y(atoms).toFixed(2)}`)
      .join(' ');
    line.setAttribute('d', path);
    area.setAttribute('d', `${path} L${x(maxHeight).toFixed(2)} ${baseY} L${x(0).toFixed(2)} ${baseY} Z`);
    placeSupplyMarker(liveStatus);
  }

  function placeSupplyMarker(status) {
    const svg = byId('supply-chart');
    const dot = byId('chart-dot');
    const label = byId('chart-label');
    if (!svg || !dot || !label) return;
    if (!status || typeof status.height !== 'number' || typeof status.unspent !== 'number') {
      dot.classList.add('is-hidden');
      label.textContent = '';
      return;
    }
    const pad = { left: 40, right: 12, top: 12, bottom: 24 };
    const width = 340;
    const heightPx = 150;
    const plotWidth = width - pad.left - pad.right;
    const plotHeight = heightPx - pad.top - pad.bottom;
    const baseY = pad.top + plotHeight;
    const maxHeight = ERA_COUNT * HALVING_INTERVAL;
    const blockHeight = Math.max(0, status.height);
    const supply = Math.max(0, status.unspent);
    const x = pad.left + (Math.min(blockHeight, maxHeight) / maxHeight) * plotWidth;
    const y = baseY - (Math.min(supply, MAX_SUPPLY) / MAX_SUPPLY) * plotHeight;
    dot.setAttribute('cx', x.toFixed(2));
    dot.setAttribute('cy', y.toFixed(2));
    dot.classList.remove('is-hidden');
    const nearRight = x > width - 110;
    label.setAttribute('x', (nearRight ? x - 8 : x + 8).toFixed(2));
    label.setAttribute('y', Math.max(y - 8, 12).toFixed(2));
    label.setAttribute('text-anchor', nearRight ? 'end' : 'start');
    label.textContent = `#${formatCount(blockHeight)} · ${formatRvc(supply)} RVC`;
    svg.setAttribute('aria-label', `Theoretical RVC issuance schedule to the 21,000,000 RVC cap. Live supply is ${formatRvc(supply)} RVC at block ${formatCount(blockHeight)}.`);
  }

  function initStatus() {
    const card = byId('status-card');
    if (!card) return;
    const openRelay = byId('open-relay');
    const refreshButton = byId('refresh-status');
    const statusTimeoutMs = 15000;
    const retryDelaysMs = [2000, 5000];
    let lastRead = '';
    let inFlight = false;
    let retryTimer = 0;
    let retryAttempt = 0;

    function showLink(href) {
      if (!openRelay) return;
      openRelay.href = `${href}/status`;
      openRelay.hidden = false;
      openRelay.removeAttribute('aria-disabled');
    }

    function hideLink() {
      if (!openRelay) return;
      openRelay.hidden = true;
      openRelay.href = '#';
    }

    function setRefreshVisible(visible) {
      if (refreshButton) refreshButton.hidden = !visible;
    }

    function setState(stateName, title, note) {
      card.dataset.state = stateName;
      setText('status-title', title);
      setText('status-note', note);
    }

    function applyStatus(status) {
      const height = Number(status.height);
      const supply = Number(status.unspent);
      const safeHeight = Number.isFinite(height) && height >= 0 ? height : 0;
      const safeSupply = Number.isFinite(supply) && supply >= 0 ? supply : 0;
      const era = Math.floor(safeHeight / HALVING_INTERVAL);
      const start = era * HALVING_INTERVAL;
      const nextHalving = (era + 1) * HALVING_INTERVAL;
      const subsidy = subsidyAt(safeHeight);
      const eraProgress = (safeHeight - start) / HALVING_INTERVAL;
      const supplyProgress = safeSupply / MAX_SUPPLY;
      const genesis = status.genesisDisplay ?? status.genesis ?? KNOWN_GENESIS;
      setText('stat-height', formatCount(safeHeight));
      setText('stat-unspent', `${formatRvc(safeSupply)} RVC`);
      setText('stat-mempool', formatCount(status.mempool));
      setText('stat-utxos', formatCount(status.utxos));
      setText('stat-mode', MODE_LABELS[status.mode] ?? 'Node');
      const genesisElement = byId('stat-genesis');
      if (genesisElement) {
        const genesisText = String(genesis);
        genesisElement.textContent = `${genesisText.slice(0, 12)}…${genesisText.slice(-8)}`;
        genesisElement.title = genesisText;
      }
      setText('stat-era', `Era ${era}`);
      setText('stat-subsidy', `${formatRvc(subsidy)} RVC`);
      setText('stat-halving', `#${formatCount(nextHalving)}`);
      setText('stat-blocks-left', formatCount(nextHalving - safeHeight));
      const eraBar = byId('era-progress');
      if (eraBar) eraBar.value = Math.min(100, Math.max(0, eraProgress * 100));
      setText('era-progress-label', formatShare(eraProgress));
      const supplyBar = byId('supply-progress');
      if (supplyBar) supplyBar.value = Math.min(100, Math.max(0, supplyProgress * 100));
      setText('supply-progress-label', formatShare(supplyProgress));
      placeSupplyMarker({ height: safeHeight, unspent: safeSupply });
      highlightEra(safeHeight);
    }

    function showUnconfigured() {
      setState(
        'unconfigured',
        'No relay advertised',
        'This page is static by design. Set the relay field in site/config.js, or append ?relay=https://relay.example.com to this URL for a one-off demo. The issuance calculator and address validation work without a relay.',
      );
      hideLink();
      setRefreshVisible(false);
    }

    function showInvalid() {
      setState(
        'invalid',
        'Relay URL not accepted',
        'Use an https:// URL, or http://127.0.0.1 / http://localhost while developing. Credentials and other schemes are rejected.',
      );
      hideLink();
      setRefreshVisible(false);
    }

    function showLive(status) {
      clearRetry();
      retryAttempt = 0;
      lastRead = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
      liveStatus = status;
      applyStatus(status);
      setState(
        'live',
        'Relay live',
        `Read from ${relay} at ${lastRead}. Only GET requests were made; no wallet data was sent.`,
      );
      showLink(relay);
      setRefreshVisible(true);
      const useCurrent = byId('use-current');
      if (useCurrent) useCurrent.hidden = false;
    }

    function clearRetry() {
      if (retryTimer) {
        clearTimeout(retryTimer);
        retryTimer = 0;
      }
    }

    function scheduleRetry() {
      clearRetry();
      if (!relay || document.hidden) return;
      const delay = retryDelaysMs[Math.min(retryAttempt, retryDelaysMs.length - 1)];
      retryAttempt += 1;
      retryTimer = setTimeout(() => {
        retryTimer = 0;
        void refresh();
      }, delay);
    }

    function showConnecting() {
      setState(
        'connecting',
        'Connecting to relay…',
        `Waiting for ${relay}/status. The first request through a tunnel can take several seconds; only a GET request is sent.`,
      );
      hideLink();
      setRefreshVisible(false);
    }

    function showOffline(message) {
      setState(
        'offline',
        'Relay unreachable',
        lastRead
          ? `Last successful read at ${lastRead}. ${message}`
          : `${message} The relay may be offline or may not allow cross-origin reads. Retrying automatically.`,
      );
      showLink(relay);
      setRefreshVisible(true);
      scheduleRetry();
    }

    async function refresh() {
      if (!relay || inFlight) return;
      clearRetry();
      inFlight = true;
      card.setAttribute('aria-busy', 'true');
      if (!liveStatus && !lastRead) showConnecting();
      if (refreshButton) refreshButton.disabled = true;
      try {
        const status = await fetchJson(`${relay}/status`, statusTimeoutMs);
        if (!status || typeof status.height !== 'number') throw new Error('unexpected status document');
        showLive(status);
      } catch (error) {
        const message = error?.name === 'AbortError'
          ? `The request timed out after ${statusTimeoutMs / 1000} seconds.`
          : `The request failed${error?.message ? ` (${error.message})` : ''}.`;
        showOffline(message);
      } finally {
        card.removeAttribute('aria-busy');
        inFlight = false;
        if (refreshButton) refreshButton.disabled = false;
      }
    }

    if (rejectedRelay) {
      showInvalid();
      return;
    }
    if (!relay) {
      showUnconfigured();
      return;
    }

    refreshButton?.addEventListener('click', () => {
      retryAttempt = 0;
      clearRetry();
      void refresh();
    });
    document.addEventListener('visibilitychange', () => {
      if (document.hidden) {
        clearRetry();
        return;
      }
      retryAttempt = 0;
      clearRetry();
      void refresh();
    });
    window.addEventListener('online', () => {
      retryAttempt = 0;
      clearRetry();
      void refresh();
    });
    void refresh();
    setInterval(() => {
      if (!document.hidden) void refresh();
    }, 45000);
  }

  // -------------------------------------------------------------------------
  // Issuance calculator, era chart, and era table.
  // -------------------------------------------------------------------------
  function initIssuance() {
    const input = byId('height-input');
    const range = byId('height-range');
    buildEraTable(byId('era-table-body'));
    buildEraChart(byId('era-chart'));

    const update = (raw, source) => {
      const parsed = Number(raw);
      const height = Math.max(0, Math.min(MAX_HEIGHT, Number.isFinite(parsed) ? Math.round(parsed) : 0));
      if (source !== input && input) input.value = String(height);
      if (source !== range && range) range.value = String(height);
      updateCalculator(height);
    };

    if (input) input.addEventListener('input', () => update(input.value, input));
    if (range) range.addEventListener('input', () => update(range.value, range));
    document.addEventListener('click', (event) => {
      const preset = event.target instanceof Element ? event.target.closest('[data-height]') : null;
      if (!preset) return;
      update(preset.dataset.height || '0', null);
    });
    const useCurrent = byId('use-current');
    if (useCurrent) {
      useCurrent.addEventListener('click', () => {
        if (liveStatus && typeof liveStatus.height === 'number') update(liveStatus.height, null);
      });
    }
    if (input) update(input.value, null);
    if (liveStatus) highlightEra(Number(liveStatus.height));
  }

  function updateCalculator(height) {
    const era = Math.floor(height / HALVING_INTERVAL);
    const start = era * HALVING_INTERVAL;
    const end = start + HALVING_INTERVAL - 1;
    const subsidy = subsidyAt(height);
    const before = era === 0 ? 0 : cumulativeAt(start - 1);
    const coins = eraIssuance(era);
    const atHeight = cumulativeAt(height);
    const nextHalving = (era + 1) * HALVING_INTERVAL;
    setText('calc-era', `Era ${era}`);
    setText('calc-subsidy', `${formatRvc(subsidy)} RVC`);
    setText('calc-range', `${formatCount(start)} – ${formatCount(end)}`);
    setText('calc-at-height', `${formatRvc(atHeight)} RVC`);
    setText('calc-before', `${formatRvc(before)} RVC`);
    setText('calc-era-coins', `${formatRvc(coins)} RVC`);
    setText('calc-share', formatShare(coins / MAX_SUPPLY));
    setText('calc-to-halving', `${formatCount(nextHalving - height)} blocks`);
  }

  function buildEraTable(body) {
    if (!body) return;
    for (let era = 0; era < ERA_COUNT; era += 1) {
      const start = era * HALVING_INTERVAL;
      const end = start + HALVING_INTERVAL - 1;
      const subsidy = subsidyAt(start);
      const cumulative = cumulativeAt(end);
      const coins = eraIssuance(era);
      const row = document.createElement('tr');
      const cells = [
        String(era),
        `${formatCount(start)} – ${formatCount(end)}`,
        `${formatRvc(subsidy)} RVC`,
        `${formatRvc(coins)} RVC`,
        `${formatRvc(cumulative)} RVC`,
        formatShare(coins / MAX_SUPPLY),
      ];
      for (const value of cells) {
        const cell = document.createElement('td');
        cell.textContent = value;
        row.append(cell);
      }
      body.append(row);
      eraRows.push({ era, row });
    }
  }

  function buildEraChart(svg) {
    if (!svg) return;
    const NS = 'http://www.w3.org/2000/svg';
    const width = 560;
    const height = 240;
    const pad = { left: 44, right: 10, top: 26, bottom: 30 };
    const plotWidth = width - pad.left - pad.right;
    const plotHeight = height - pad.top - pad.bottom;
    const baseY = pad.top + plotHeight;
    const maxShare = eraIssuance(0) / MAX_SUPPLY;
    const count = 12;
    const step = plotWidth / count;
    const barWidth = Math.min(30, step * 0.62);
    const y = (share) => baseY - (share / maxShare) * plotHeight;
    const svgEl = (name, attrs, text) => {
      const element = document.createElementNS(NS, name);
      for (const [key, value] of Object.entries(attrs)) element.setAttribute(key, String(value));
      if (text !== undefined) element.textContent = text;
      return element;
    };

    for (const fraction of [0, 0.5, 1]) {
      const yPos = y(maxShare * fraction);
      svg.append(svgEl('line', {
        class: 'era-grid',
        x1: pad.left,
        y1: yPos.toFixed(1),
        x2: width - pad.right,
        y2: yPos.toFixed(1),
      }));
      svg.append(svgEl('text', {
        class: 'era-axis-text',
        x: pad.left - 7,
        y: (yPos + 3.5).toFixed(1),
        'text-anchor': 'end',
      }, `${Math.round(fraction * 100)}%`));
    }

    for (let era = 0; era < count; era += 1) {
      const subsidy = subsidyAt(era * HALVING_INTERVAL);
      const coins = eraIssuance(era);
      const share = coins / MAX_SUPPLY;
      const barHeight = Math.max((share / maxShare) * plotHeight, 1.5);
      const x = pad.left + era * step + (step - barWidth) / 2;
      const group = svgEl('g', {});
      group.append(svgEl('title', {}, `Era ${era}: ${formatRvc(coins)} RVC (${formatShare(share)} of cap) · ${formatRvc(subsidy)} RVC per block · blocks ${formatCount(era * HALVING_INTERVAL)}–${formatCount((era + 1) * HALVING_INTERVAL - 1)}`));
      const rect = svgEl('rect', {
        class: 'era-bar-rect',
        x: x.toFixed(2),
        y: (baseY - barHeight).toFixed(2),
        width: barWidth.toFixed(2),
        height: barHeight.toFixed(2),
        rx: 2,
      });
      const label = svgEl('text', {
        class: 'era-bar-label',
        x: (x + barWidth / 2).toFixed(2),
        y: (baseY - barHeight - 6).toFixed(2),
        'text-anchor': 'middle',
      }, compactPercent(share));
      group.append(rect, label);
      svg.append(group);
      svg.append(svgEl('text', {
        class: 'era-number',
        x: (x + barWidth / 2).toFixed(2),
        y: height - 10,
        'text-anchor': 'middle',
      }, String(era)));
      eraBars.push({ era, rect, label });
    }
  }

  function highlightEra(height) {
    const era = Math.floor(height / HALVING_INTERVAL);
    for (const entry of eraRows) entry.row.classList.toggle('is-current', entry.era === era);
    for (const entry of eraBars) {
      const current = entry.era === era;
      entry.rect.classList.toggle('is-current', current);
      entry.label.classList.toggle('is-current', current);
    }
  }

  // -------------------------------------------------------------------------
  // Address validation (Base58Check + WebCrypto SHA-256d) and relay lookup.
  // -------------------------------------------------------------------------
  function base58Decode(text) {
    let value = 0n;
    for (const character of text) {
      const index = BASE58_ALPHABET.indexOf(character);
      if (index < 0) return null;
      value = value * 58n + BigInt(index);
    }
    const bytes = [];
    let remaining = value;
    while (remaining > 0n) {
      bytes.unshift(Number(remaining & 0xffn));
      remaining >>= 8n;
    }
    let zeros = 0;
    while (zeros < text.length && text[zeros] === '1') zeros += 1;
    return Uint8Array.from([...new Array(zeros).fill(0), ...bytes]);
  }

  async function sha256(bytes) {
    return new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  }

  async function hash256(bytes) {
    return sha256(await sha256(bytes));
  }

  async function isValidAddress(address) {
    if (typeof address !== 'string' || address.length < 26 || address.length > 64) return false;
    const bytes = base58Decode(address);
    if (!bytes || bytes.length !== 25 || bytes[0] !== 0x52) return false;
    if (!globalThis.crypto?.subtle) throw new Error('WebCrypto is unavailable in this browser context');
    const digest = await hash256(bytes.subarray(0, 21));
    for (let index = 0; index < 4; index += 1) {
      if (digest[index] !== bytes[21 + index]) return false;
    }
    return true;
  }

  function displayTxId(hex) {
    const clean = String(hex || '').toLowerCase();
    if (!/^[0-9a-f]+$/.test(clean) || clean.length % 2 !== 0) return '';
    return (clean.match(/../g) || []).reverse().join('');
  }

  function initLookup() {
    const input = byId('lookup-address');
    const button = byId('lookup-button');
    if (!input || !button) return;
    const status = byId('lookup-status');
    const results = byId('lookup-results');
    let busy = false;

    const showStatus = (message, state) => {
      if (!status) return;
      status.textContent = message;
      status.dataset.state = state;
    };

    async function runLookup() {
      if (busy) return;
      const address = input.value.trim();
      if (!address) {
        showStatus('Enter a RevoCoin address first.', 'error');
        if (results) results.hidden = true;
        return;
      }
      busy = true;
      button.disabled = true;
      showStatus('Validating the address checksum…', 'busy');
      try {
        const valid = await isValidAddress(address);
        if (!valid) {
          showStatus('That is not a valid RevoCoin address. A valid address is Base58Check with version byte 0x52 and a 20-byte public-key hash.', 'error');
          if (results) results.hidden = true;
          return;
        }
        if (!relay) {
          showStatus(rejectedRelay
            ? 'The relay URL on this page was rejected. Use an https:// URL or a local loopback relay, then try again.'
            : 'Valid RevoCoin address. No relay is configured on this page, so balance lookup needs ?relay=https://relay.example.com or a configured deployment.', 'info');
          if (results) results.hidden = true;
          return;
        }
        showStatus('Valid address. Reading balance and UTXOs from the relay…', 'busy');
        const [statusDoc, balanceDoc, utxosDoc] = await Promise.all([
          fetchJson(`${relay}/status`),
          fetchJson(`${relay}/balance/${encodeURIComponent(address)}`),
          fetchJson(`${relay}/utxos/${encodeURIComponent(address)}`),
        ]);
        if (!statusDoc || typeof statusDoc.height !== 'number'
          || !balanceDoc || typeof balanceDoc.balance !== 'number'
          || !Array.isArray(utxosDoc)) {
          throw new Error('unexpected relay response');
        }
        renderLookup(statusDoc, balanceDoc, utxosDoc);
        showStatus(`Valid address. Read from ${relay} at block #${formatCount(statusDoc.height)} using GET requests only.`, 'ok');
      } catch (error) {
        if (results) results.hidden = true;
        showStatus(error?.name === 'AbortError'
          ? 'The relay request timed out after 15 seconds.'
          : `Lookup failed${error?.message ? ` (${error.message})` : ''}.`, 'error');
      } finally {
        busy = false;
        button.disabled = false;
      }
    }

    button.addEventListener('click', () => { void runLookup(); });
    input.addEventListener('keydown', (event) => {
      if (event.key === 'Enter') {
        event.preventDefault();
        void runLookup();
      }
    });
  }

  function renderLookup(statusDoc, balanceDoc, utxosDoc) {
    const height = Number(statusDoc.height);
    const nextHeight = height + 1;
    const balance = Number(balanceDoc.balance);
    const relayNumber = (value) => (typeof value === 'number' && Number.isFinite(value) ? value : null);
    const relaySpendable = relayNumber(balanceDoc.spendable);
    const relayPending = relayNumber(balanceDoc.pendingLocked);
    const relayImmature = relayNumber(balanceDoc.immature);
    const coins = utxosDoc.filter((coin) => coin
      && typeof coin.amount === 'number'
      && typeof coin.height === 'number');
    let maturitySpendable = 0;
    let pendingFromCoins = 0;
    const entries = coins.map((coin) => {
      const pending = coin.pendingSpent === true;
      const mature = !coin.coinbase || nextHeight - coin.height >= COINBASE_MATURITY;
      if (pending) pendingFromCoins += coin.amount;
      else if (mature) maturitySpendable += coin.amount;
      return { ...coin, pending, mature, maturesAt: coin.height + COINBASE_MATURITY };
    }).sort((left, right) => right.height - left.height || right.amount - left.amount);
    const pendingLocked = relayPending ?? pendingFromCoins;
    // Current relays report the pending lock directly.  Older relays only know
    // coinbase maturity, so fall back to computing spendable from the UTXO list.
    const spendable = relaySpendable ?? maturitySpendable;
    const immature = relayImmature ?? Math.max(0, balance - maturitySpendable - pendingFromCoins);
    setText('lookup-balance', `${formatRvc(balance)} RVC`);
    setText('lookup-spendable', `${formatRvc(spendable)} RVC`);
    setText('lookup-pending', `${formatRvc(pendingLocked)} RVC`);
    setText('lookup-immature', `${formatRvc(immature)} RVC`);
    setText('lookup-utxos', formatCount(entries.length));

    const body = byId('lookup-utxo-body');
    if (body) {
      body.replaceChildren();
      if (entries.length === 0) {
        const row = document.createElement('tr');
        const cell = document.createElement('td');
        cell.colSpan = 5;
        cell.textContent = 'No unspent outputs at this address.';
        row.append(cell);
        body.append(row);
      }
      for (const coin of entries) {
        const row = document.createElement('tr');
        const txCell = document.createElement('td');
        txCell.className = 'mono';
        const displayId = displayTxId(coin.txId);
        txCell.textContent = displayId ? `${displayId.slice(0, 16)}…` : '—';
        txCell.title = displayId;
        const amountCell = document.createElement('td');
        amountCell.textContent = `${formatRvc(coin.amount)} RVC`;
        const heightCell = document.createElement('td');
        heightCell.textContent = `#${formatCount(coin.height)}`;
        const typeCell = document.createElement('td');
        typeCell.textContent = coin.coinbase ? 'coinbase' : 'regular';
        const statusCell = document.createElement('td');
        const pill = document.createElement('span');
        if (coin.pending) {
          pill.className = 'pill pending';
          pill.textContent = 'pending spend · locked';
        } else if (coin.mature) {
          pill.className = `pill ${coin.coinbase ? 'mature' : 'spendable'}`;
          pill.textContent = coin.coinbase ? 'mature' : 'spendable';
        } else {
          pill.className = 'pill immature';
          pill.textContent = `immature · matures at #${formatCount(coin.maturesAt)}`;
        }
        statusCell.append(pill);
        row.append(txCell, amountCell, heightCell, typeCell, statusCell);
        body.append(row);
      }
    }
    const results = byId('lookup-results');
    if (results) results.hidden = false;
  }

  // -------------------------------------------------------------------------
  // Boot the independent widgets.  None of them requires the others.
  // -------------------------------------------------------------------------
  if (byId('height-input') || byId('era-chart')) initIssuance();
  if (byId('lookup-address')) initLookup();
  initStatus();
})();
