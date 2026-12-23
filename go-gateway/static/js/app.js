// Nexus Polyglot Client App: Go • Rust • Carbon Orchestrator
document.addEventListener('DOMContentLoaded', () => {
  initStatusPolling();
  initCarbonStudio();
  initTelemetryStream();
  initBenchmarkArena();
  initOsTerminal();
});

function escapeHtml(text) {
  return String(text).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
}

// --- 1. Status Polling ---
async function initStatusPolling() {
  async function poll() {
    try {
      const res = await fetch('/api/status');
      if (res.ok) {
        const data = await res.json();
        updateNodeCards(data);
      }
    } catch (e) {
      console.warn('Status poll error:', e);
    }
  }
  poll();
  setInterval(poll, 4000);
}

function updateNodeCards(data) {
  // Go Card
  const goG = document.getElementById('go-goroutines');
  const goV = document.getElementById('go-version');
  if (data.gateway_go) {
    goG.textContent = `${data.gateway_go.goroutines} Goroutines`;
    goV.textContent = `${data.gateway_go.version} (${data.gateway_go.heap_alloc_mb.toFixed(1)} MB heap)`;
  }

  // Rust Card
  const rustStatus = document.getElementById('rust-status');
  const rustDetail = document.getElementById('rust-detail');
  const rustIndicator = document.getElementById('rust-indicator');
  if (data.engine_rust) {
    if (data.engine_rust.online) {
      rustStatus.textContent = 'ONLINE (Port 9091)';
      rustIndicator.className = 'status-indicator online';
      if (data.engine_rust.stats) {
        rustDetail.textContent = `${data.engine_rust.stats.total_ops} operations computed`;
      } else {
        rustDetail.textContent = 'Compute daemon';
      }
    } else {
      rustStatus.textContent = 'OFFLINE (Daemon down)';
      rustIndicator.className = 'status-indicator offline';
      rustDetail.textContent = 'Start nexus-daemon';
    }
  }

  const carbonReady = Boolean(data.module_carbon && data.module_carbon.toolchain_ready);
  document.getElementById('carbon-status').textContent = carbonReady ? 'READY' : 'NOT BUILT (run make carbon)';
  document.getElementById('carbon-indicator').className = `status-indicator ${carbonReady ? 'online' : 'offline'}`;

  const kernelOnline = Boolean(data.os_kernel && data.os_kernel.online);
  document.getElementById('os-kernel-badge').textContent = kernelOnline ? 'KERNEL SIMULATION ONLINE' : 'KERNEL SIMULATION OFFLINE';
}

// --- 2. Google Carbon Interactive Studio ---
const kernelFunctionMap = {
  'matrix_transform.carbon': { fn: 'RunMatrixBenchmark', arg: '2000' },
  'telemetry_filter.carbon': { fn: 'RunTelemetryBatch', arg: '1000' },
  'crypto_primitives.carbon': { fn: 'RunCryptoBenchmark', arg: '100' },
  'interop_demo.carbon': { fn: 'BenchmarkCppBridge', arg: '2000' }
};

let currentAst = null;

function initCarbonStudio() {
  const fileSelect = document.getElementById('carbon-file-select');
  const codeEditor = document.getElementById('carbon-code-editor');
  const filenameDisplay = document.getElementById('current-filename');
  const consoleOutput = document.getElementById('carbon-console');
  const btnRun = document.getElementById('btn-run-carbon');
  const btnAst = document.getElementById('btn-view-ast');

  async function loadKernelFile(filename) {
    filenameDisplay.textContent = filename;
    consoleOutput.textContent = `Loading ${filename}...`;
    try {
      const res = await fetch(`/api/carbon/file?name=${encodeURIComponent(filename)}`);
      if (res.ok) {
        const data = await res.json();
        codeEditor.value = data.content;
        currentAst = data.ast ? data.ast.ast : null;
        consoleOutput.textContent = `// Loaded ${filename} successfully.\n// Edit it if you like, then execute it with the Carbon interpreter.`;
      } else {
        consoleOutput.textContent = `Error loading file: ${res.status} ${res.statusText}`;
      }
    } catch (e) {
      consoleOutput.textContent = `Error loading file: ${e.message}`;
    }
  }

  fileSelect.addEventListener('change', (e) => {
    loadKernelFile(e.target.value);
  });

  // Initial load
  loadKernelFile(fileSelect.value);

  // Execute Carbon Kernel
  btnRun.addEventListener('click', async () => {
    const filename = fileSelect.value;
    const config = kernelFunctionMap[filename] || { fn: 'RunMatrixBenchmark', arg: '1000' };
    const customSource = codeEditor.value;

    consoleOutput.textContent = `Running the Carbon kernel...\nFile: ${filename}\nTarget Function: ${config.fn}(${config.arg})\n---`;

    try {
      const res = await fetch('/api/carbon/custom', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          source: customSource,
          function: config.fn,
          arg: config.arg
        })
      });

      const data = await res.json();
      if (data.success && data.execution) {
        const exec = data.execution;
        currentAst = data.ast ? data.ast.ast : currentAst;
        const ms = (exec.elapsed_ns / 1000000).toFixed(4);
        consoleOutput.textContent = [
          `Function:   ${exec.function}(${config.arg})`,
          `Result:     ${exec.result_text}`,
          `Time:       ${exec.elapsed_ns} ns (${ms} ms), interpreted`,
          `Steps:      ${exec.steps_executed}`
        ].join('\n');
      } else {
        consoleOutput.textContent = `Execution Error:\n${data.error || JSON.stringify(data)}`;
      }
    } catch (e) {
      consoleOutput.textContent = `Network / Execution Exception: ${e.message}`;
    }
  });

  // View AST
  btnAst.addEventListener('click', () => {
    if (!currentAst) {
      consoleOutput.textContent = 'AST not available. Click "Execute Kernel" to build the AST.';
      return;
    }
    consoleOutput.textContent = `=== ABSTRACT SYNTAX TREE ===\n` + JSON.stringify(currentAst, null, 2);
  });
}

// --- 3. Real-Time Telemetry Stream & Canvas Visualizer ---
function initTelemetryStream() {
  const canvas = document.getElementById('telemetryCanvas');
  const ctx = canvas.getContext('2d');

  const valTemp = document.getElementById('val-temp');
  const valPress = document.getElementById('val-press');
  const valVib = document.getElementById('val-vib');
  const valRisk = document.getElementById('val-risk');
  const logEntries = document.getElementById('telemetry-log-entries');

  const historyLength = 60;
  const tempData = new Array(historyLength).fill(75);
  const pressData = new Array(historyLength).fill(100);
  const vibData = new Array(historyLength).fill(2.5);

  function drawTelemetryChart() {
    ctx.clearRect(0, 0, canvas.width, canvas.height);

    // Draw grid
    ctx.strokeStyle = 'rgba(255, 255, 255, 0.05)';
    ctx.lineWidth = 1;
    for (let y = 30; y < canvas.height; y += 35) {
      ctx.beginPath();
      ctx.moveTo(0, y);
      ctx.lineTo(canvas.width, y);
      ctx.stroke();
    }

    // Helper to draw series
    function drawSeries(data, min, max, color) {
      ctx.strokeStyle = color;
      ctx.lineWidth = 2;
      ctx.beginPath();
      const stepX = canvas.width / (historyLength - 1);
      for (let i = 0; i < data.length; i++) {
        const x = i * stepX;
        const norm = (data[i] - min) / (max - min);
        const y = canvas.height - (norm * (canvas.height - 20) + 10);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.stroke();
    }

    // Draw lines
    drawSeries(tempData, 60, 105, '#00add8');     // Go Blue (Temp)
    drawSeries(pressData, 90, 135, '#f74c00');    // Rust Orange (Pressure)
    drawSeries(vibData, 1.0, 6.0, '#4285f4');     // Carbon Blue (Vibration)
  }

  // Connect SSE
  const streamStatus = document.getElementById('stream-status');
  const sse = new EventSource('/api/telemetry/stream');
  sse.onopen = () => { streamStatus.textContent = 'STREAMING (4 Hz)'; };
  sse.onerror = () => { streamStatus.textContent = 'DISCONNECTED'; };
  sse.onmessage = (event) => {
    try {
      const data = JSON.parse(event.data);

      valTemp.textContent = `${data.temperature} °C`;
      valPress.textContent = `${data.pressure} bar`;
      valVib.textContent = `${data.vibration} g`;
      valRisk.textContent = data.carbon_risk ?? 'unavailable';

      if (parseFloat(data.carbon_risk) > 5.0) {
        valRisk.style.color = '#ef4444';
      } else {
        valRisk.style.color = '#10b981';
      }

      tempData.shift(); tempData.push(parseFloat(data.temperature));
      pressData.shift(); pressData.push(parseFloat(data.pressure));
      vibData.shift(); vibData.push(parseFloat(data.vibration));

      drawTelemetryChart();

      // Log append
      const line = document.createElement('div');
      line.className = 'log-line';
      line.textContent = `[#${data.seq}] Carbon risk ${data.carbon_risk ?? 'unavailable'} (${data.status})`;
      logEntries.prepend(line);
      while (logEntries.children.length > 5) {
        logEntries.removeChild(logEntries.lastChild);
      }

    } catch (e) {
      console.error('SSE parse error:', e);
    }
  };

  drawTelemetryChart();
}

// --- 4. Tri-Language Benchmark Arena ---
function initBenchmarkArena() {
  const btnRun = document.getElementById('btn-run-benchmark');
  const spinner = document.getElementById('bench-spinner');
  const resultsContainer = document.getElementById('benchmark-results-container');

  btnRun.addEventListener('click', async () => {
    const mIters = parseInt(document.getElementById('input-matrix').value) || 2000;
    const tSamples = parseInt(document.getElementById('input-telemetry').value) || 1000;
    const cBlocks = parseInt(document.getElementById('input-crypto').value) || 100;

    spinner.style.display = 'inline-block';
    btnRun.disabled = true;

    try {
      const res = await fetch('/api/benchmark', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          matrix_iters: mIters,
          telemetry_samples: tSamples,
          crypto_blocks: cBlocks
        })
      });

      if (res.ok) {
        const suite = await res.json();
        renderBenchmarkSuite(suite, resultsContainer);
      } else {
        const body = await res.json().catch(() => ({}));
        resultsContainer.innerHTML = `<div class="placeholder-msg" style="color: #ef4444">Benchmark failed: ${escapeHtml(body.error || res.statusText)}</div>`;
      }
    } catch (e) {
      resultsContainer.innerHTML = `<div class="placeholder-msg" style="color: #ef4444">Network error: ${escapeHtml(e.message)}</div>`;
    } finally {
      spinner.style.display = 'none';
      btnRun.disabled = false;
    }
  });
}

function renderBenchmarkSuite(suite, container) {
  container.innerHTML = '';

  function renderTaskCard(task) {
    const card = document.createElement('div');
    card.className = 'task-card';

    const cardHeader = document.createElement('div');
    cardHeader.className = 'task-card-header';
    cardHeader.innerHTML = `
      <div>
        <div class="task-title">${task.task_name}</div>
        <div style="font-size: 0.75rem; color: var(--text-muted);">${task.description}</div>
      </div>
      <div class="task-iters">${task.iterations.toLocaleString()} Iterations</div>
    `;
    card.appendChild(cardHeader);

    const langGrid = document.createElement('div');
    langGrid.className = 'lang-grid';

    const langs = ['Go', 'Rust', 'Carbon'];
    langs.forEach(langKey => {
      const metric = task.languages[langKey];
      const col = document.createElement('div');
      col.className = 'lang-col';

      let titleColor = '#00add8';
      if (langKey === 'Rust') titleColor = '#f74c00';
      if (langKey === 'Carbon') titleColor = '#4285f4';

      if (metric && metric.status === 'SUCCESS') {
        const ms = (metric.elapsed_ns / 1000000).toFixed(3);
        const ops = metric.ops_per_sec ? metric.ops_per_sec.toLocaleString(undefined, { maximumFractionDigits: 0 }) : '--';
        col.innerHTML = `
          <div class="col-header">
            <span class="col-title" style="color: ${titleColor};">${metric.language}</span>
          </div>
          <div class="col-time">${ms} ms</div>
          <div class="col-ops">${ops} ops/sec</div>
          <div class="col-val">Result: ${metric.calculated_value.toFixed(2)}</div>
        `;
      } else {
        col.innerHTML = `
          <div class="col-header">
            <span class="col-title" style="color: ${titleColor};">${langKey}</span>
          </div>
          <div style="font-size: 0.8rem; color: #ef4444;">${escapeHtml(metric ? metric.status : 'N/A')}</div>
        `;
      }
      langGrid.appendChild(col);
    });

    card.appendChild(langGrid);

    const verdict = document.createElement('div');
    verdict.className = 'col-ops';
    verdict.textContent = [
      task.results_match ? 'All three results match.' : 'The three results could not be confirmed to match.',
      task.fastest && task.speedup ? `${task.fastest} was fastest, ${task.speedup}.` : ''
    ].join(' ').trim();
    card.appendChild(verdict);
    return card;
  }

  container.appendChild(renderTaskCard(suite.matrix_task));
  container.appendChild(renderTaskCard(suite.telemetry_task));
  container.appendChild(renderTaskCard(suite.crypto_task));
}

// --- 5. NexusOS Interactive TTY Terminal ---
function initOsTerminal() {
  const termOutput = document.getElementById('os-terminal-output');
  const termInput = document.getElementById('os-terminal-input');
  const btnSend = document.getElementById('btn-term-send');
  const pills = document.querySelectorAll('.cmd-pill');

  async function executeCommand(cmd) {
    const trimmed = cmd.trim();
    if (!trimmed) return;

    if (trimmed === 'clear') {
      termOutput.textContent = 'nexus-sh: terminal cleared.';
      return;
    }

    // Append user input
    termOutput.textContent += `\nroot@nexus-os:~# ${trimmed}\n`;
    termOutput.scrollTop = termOutput.scrollHeight;

    try {
      const res = await fetch('/api/os/exec', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ command: trimmed })
      });

      if (res.ok) {
        const data = await res.json();
        if (data.output) {
          termOutput.textContent += data.output + '\n';
        } else if (data.error) {
          termOutput.textContent += `[Error] ${data.error}\n`;
        }
      } else {
        termOutput.textContent += `[Error] Failed to execute: ${res.statusText}\n`;
      }
    } catch (e) {
      termOutput.textContent += `[Network Error] Gateway not reachable: ${e.message}\n`;
    }

    termOutput.scrollTop = termOutput.scrollHeight;
  }

  btnSend.addEventListener('click', () => {
    executeCommand(termInput.value);
    termInput.value = '';
  });

  termInput.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') {
      executeCommand(termInput.value);
      termInput.value = '';
    }
  });

  pills.forEach(pill => {
    pill.addEventListener('click', () => {
      const cmd = pill.getAttribute('data-cmd');
      if (cmd) {
        executeCommand(cmd);
      }
    });
  });
}
