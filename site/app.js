(() => {
  'use strict';

  const ATOMS_PER_RVC = 100_000_000;
  const KNOWN_GENESIS = '00000137f68ad3fbb13a7966b7a48b27653d3db611a294b381e990bc031948b0';
  const MODE_LABELS = {
    public: 'Public relay',
    'read-only': 'Read-only',
    writable: 'Writable (local)',
  };

  const card = document.getElementById('status-card');
  if (!card) return;

  const config = window.REVOCOIN_SITE ?? {};
  const params = new URLSearchParams(window.location.search);
  const queryRelay = params.get('relay');
  const requestedRelay = (queryRelay || config.relay || '').trim();
  const relay = normalizeRelay(requestedRelay);
  const rejectedRelay = Boolean(requestedRelay) && !relay;
  const openRelay = document.getElementById('open-relay');
  const refreshButton = document.getElementById('refresh-status');

  let lastRead = '';
  let inFlight = false;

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
    const element = document.getElementById(id);
    if (element) element.textContent = value;
  }

  function setValues(status) {
    const genesis = status.genesisDisplay ?? status.genesis ?? KNOWN_GENESIS;
    setText('stat-height', formatCount(status.height));
    setText('stat-unspent', `${formatAmount(status.unspent)} RVC`);
    setText('stat-mempool', formatCount(status.mempool));
    setText('stat-utxos', formatCount(status.utxos));
    setText('stat-mode', MODE_LABELS[status.mode] ?? 'Node');
    const genesisElement = document.getElementById('stat-genesis');
    if (genesisElement) {
      genesisElement.textContent = `${genesis.slice(0, 12)}…${genesis.slice(-8)}`;
      genesisElement.title = genesis;
    }
  }

  function formatCount(value) {
    return Number.isFinite(Number(value)) ? Number(value).toLocaleString('en-US') : '—';
  }

  function formatAmount(value) {
    const amount = Number(value) / ATOMS_PER_RVC;
    return Number.isFinite(amount)
      ? amount.toLocaleString('en-US', { maximumFractionDigits: 8 })
      : '—';
  }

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

  function showUnconfigured() {
    setState(
      'unconfigured',
      'No relay advertised',
      'This page is static by design. Set the relay field in site/config.js, or append ?relay=https://relay.example.com to this URL for a one-off demo.',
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
    lastRead = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
    setValues(status);
    setState(
      'live',
      'Relay live',
      `Read from ${relay} at ${lastRead}. Only GET /status was requested; no wallet data was sent.`,
    );
    showLink(relay);
    setRefreshVisible(true);
  }

  function showOffline(message) {
    setState(
      'offline',
      'Relay unreachable',
      lastRead
        ? `Last successful read at ${lastRead}. ${message}`
        : `${message} The relay may be offline or may not allow cross-origin reads.`,
    );
    showLink(relay);
    setRefreshVisible(true);
  }

  async function refresh() {
    if (!relay || inFlight) return;
    inFlight = true;
    card.setAttribute('aria-busy', 'true');
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 6000);
    try {
      const response = await fetch(`${relay}/status`, {
        cache: 'no-store',
        signal: controller.signal,
      });
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      const status = await response.json();
      if (!status || typeof status.height !== 'number') throw new Error('unexpected status document');
      showLive(status);
    } catch (error) {
      const message = error?.name === 'AbortError'
        ? 'The request timed out after 6 seconds.'
        : `The request failed${error?.message ? ` (${error.message})` : ''}.`;
      showOffline(message);
    } finally {
      clearTimeout(timeout);
      card.removeAttribute('aria-busy');
      inFlight = false;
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

  refreshButton?.addEventListener('click', () => { void refresh(); });
  void refresh();
  setInterval(() => {
    if (!document.hidden) void refresh();
  }, 45_000);
})();
