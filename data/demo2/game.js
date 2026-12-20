(function () {
  var COLS = 20;
  var ROWS = 20;
  var CELL = 16;
  var MAX_SCORES = 10;
  var MAX_NAME = 12;
  var canvas = document.getElementById("board");
  var ctx = canvas.getContext("2d");
  var scoreEl = document.getElementById("score");
  var bestEl = document.getElementById("best");
  var statusEl = document.getElementById("status");
  var hintEl = document.getElementById("disk-hint");
  var startBtn = document.getElementById("btn-start");
  var pauseBtn = document.getElementById("btn-pause");
  var saveBtn = document.getElementById("btn-save");
  var scoreForm = document.getElementById("score-form");
  var nameInput = document.getElementById("player-name");
  var listEl = document.getElementById("score-list");
  var emptyEl = document.getElementById("score-empty");

  var snake, dir, nextDir, food, score, best;
  var running, paused, over, busy, timer, saved;
  var board = [];

  function setStatus(text, isError) {
    statusEl.textContent = text;
    statusEl.className = isError ? "status error" : "status";
  }

  function occupy(x, y) {
    var i;
    for (i = 0; i < snake.length; i++) {
      if (snake[i].x === x && snake[i].y === y) return true;
    }
    return false;
  }

  function placeFood() {
    var empty = [];
    var x, y;
    for (y = 0; y < ROWS; y++) {
      for (x = 0; x < COLS; x++) {
        if (!occupy(x, y)) empty.push({ x: x, y: y });
      }
    }
    food = empty.length ? empty[Math.floor(Math.random() * empty.length)] : null;
  }

  function tickMs() {
    return Math.max(80, 150 - score * 3);
  }

  function typing(ev) {
    var t = ev.target;
    return t && (t.tagName === "INPUT" || t.tagName === "TEXTAREA");
  }

  function escapeHtml(s) {
    return String(s).replace(/[&<>"']/g, function (c) {
      return ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c];
    });
  }

  function topScore() {
    return board.length ? board[0].score : 0;
  }

  function sortBoard(list) {
    return list.slice().sort(function (a, b) {
      return b.score - a.score;
    }).slice(0, MAX_SCORES);
  }

  function renderBoard() {
    best = topScore();
    bestEl.textContent = String(best);
    if (!board.length) {
      listEl.innerHTML = "";
      emptyEl.hidden = false;
      return;
    }
    emptyEl.hidden = true;
    listEl.innerHTML = board.map(function (row, i) {
      return "<li><span>" + (i + 1) + ". " + escapeHtml(row.name) +
        "</span><span class=\"pts\">" + row.score + "</span></li>";
    }).join("");
  }

  function showSave(on) {
    scoreForm.hidden = !on;
    if (on) nameInput.focus();
  }

  function reset() {
    snake = [{ x: 8, y: 10 }, { x: 7, y: 10 }, { x: 6, y: 10 }];
    dir = { x: 1, y: 0 };
    nextDir = { x: 1, y: 0 };
    score = 0;
    over = false;
    paused = false;
    running = false;
    saved = false;
    scoreEl.textContent = "0";
    showSave(false);
    placeFood();
    draw();
  }

  function stopTimer() {
    if (timer) {
      clearTimeout(timer);
      timer = 0;
    }
  }

  function loop() {
    stopTimer();
    if (!running || paused || over) return;
    timer = setTimeout(function () {
      step();
      loop();
    }, tickMs());
  }

  function endGame(text) {
    over = true;
    running = false;
    stopTimer();
    setStatus(text);
    showSave(true);
    draw();
  }

  function step() {
    var head;
    if (!running || paused || over) return;
    dir = nextDir;
    head = { x: snake[0].x + dir.x, y: snake[0].y + dir.y };
    if (head.x < 0 || head.y < 0 || head.x >= COLS || head.y >= ROWS || occupy(head.x, head.y)) {
      endGame("Game over. Score " + score + ". Enter a name to save.");
      return;
    }
    snake.unshift(head);
    if (food && head.x === food.x && head.y === food.y) {
      score += 1;
      scoreEl.textContent = String(score);
      placeFood();
      if (!food) {
        endGame("Board full. Score " + score + ". Enter a name to save.");
        return;
      }
    } else {
      snake.pop();
    }
    draw();
  }

  function draw() {
    var i;
    ctx.fillStyle = "#fffaf3";
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.strokeStyle = "#d9cfc0";
    ctx.lineWidth = 1;
    for (i = 0; i <= COLS; i++) {
      ctx.beginPath();
      ctx.moveTo(i * CELL + 0.5, 0);
      ctx.lineTo(i * CELL + 0.5, canvas.height);
      ctx.stroke();
      ctx.beginPath();
      ctx.moveTo(0, i * CELL + 0.5);
      ctx.lineTo(canvas.width, i * CELL + 0.5);
      ctx.stroke();
    }
    if (food) {
      ctx.fillStyle = "#8a3b12";
      ctx.fillRect(food.x * CELL + 3, food.y * CELL + 3, CELL - 6, CELL - 6);
    }
    snake.forEach(function (p, idx) {
      ctx.fillStyle = idx === 0 ? "#215c38" : "#2f7a4a";
      ctx.fillRect(p.x * CELL + 1, p.y * CELL + 1, CELL - 2, CELL - 2);
    });
    if (paused && running) {
      ctx.fillStyle = "rgb(29 26 22 / .45)";
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      ctx.fillStyle = "#fffaf3";
      ctx.font = "20px Georgia, serif";
      ctx.textAlign = "center";
      ctx.fillText("Paused", canvas.width / 2, canvas.height / 2 + 6);
    }
    if (over) {
      ctx.fillStyle = "rgb(29 26 22 / .55)";
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      ctx.fillStyle = "#fffaf3";
      ctx.font = "20px Georgia, serif";
      ctx.textAlign = "center";
      ctx.fillText("Game over", canvas.width / 2, canvas.height / 2 + 6);
    }
  }

  function start() {
    reset();
    running = true;
    setStatus("Playing.");
    startBtn.textContent = "Restart";
    loop();
  }

  function togglePause() {
    if (!running || over) return;
    paused = !paused;
    setStatus(paused ? "Paused." : "Playing.");
    draw();
    if (!paused) loop();
    else stopTimer();
  }

  function turn(dx, dy) {
    if (over) return;
    if (!running) start();
    if (dx === -dir.x && dy === -dir.y) return;
    if (snake.length > 1 && dx === -nextDir.x && dy === -nextDir.y) return;
    nextDir = { x: dx, y: dy };
  }

  function dirFromKey(key) {
    if (key === "ArrowUp" || key === "w" || key === "W") return [0, -1];
    if (key === "ArrowDown" || key === "s" || key === "S") return [0, 1];
    if (key === "ArrowLeft" || key === "a" || key === "A") return [-1, 0];
    if (key === "ArrowRight" || key === "d" || key === "D") return [1, 0];
    return null;
  }

  function parseBoard(data) {
    var rows = [];
    if (data && Array.isArray(data.scores)) {
      data.scores.forEach(function (row) {
        var name, pts;
        if (!row) return;
        name = String(row.name || "").trim().slice(0, MAX_NAME);
        pts = row.score | 0;
        if (name && pts >= 0) rows.push({ name: name, score: pts });
      });
    } else if (data && typeof data.best === "number" && data.best >= 0) {
      rows.push({ name: "Player", score: data.best | 0 });
    } else if (data) {
      throw new Error("Invalid data");
    }
    return sortBoard(rows);
  }

  async function loadBoard() {
    setStatus("Reading floppy …");
    try {
      var res = await fetch("/db/snake");
      if (res.status === 404) {
        board = [];
        renderBoard();
        if (!running) setStatus("Ready. No saved scores.");
        return;
      }
      if (!res.ok) throw new Error("Read failed");
      board = parseBoard(JSON.parse(await res.text()));
      renderBoard();
      if (!running) setStatus("Ready.");
    } catch (err) {
      board = [];
      renderBoard();
      if (!running) setStatus("Could not read scoreboard. " + err.message, true);
    }
  }

  async function saveScore(ev) {
    var name, next;
    ev.preventDefault();
    if (!over || saved || busy) return;
    name = nameInput.value.trim().slice(0, MAX_NAME);
    if (!name) {
      setStatus("Enter a name.", true);
      nameInput.focus();
      return;
    }
    busy = true;
    saveBtn.disabled = true;
    hintEl.hidden = true;
    setStatus("Writing floppy …");
    next = sortBoard(board.concat([{ name: name, score: score }]));
    try {
      var res = await fetch("/db/snake", {
        method: "PUT",
        headers: { "Content-Type": "application/octet-stream" },
        body: JSON.stringify({ scores: next })
      });
      if (!res.ok) throw new Error("Save failed (" + res.status + ")");
      board = next;
      saved = true;
      renderBoard();
      showSave(false);
      setStatus("Score saved.");
      hintEl.hidden = false;
      hintEl.textContent = "Write finished. Remove the floppy or set write-protect only after the LED is off.";
    } catch (err) {
      setStatus(err.message, true);
    }
    busy = false;
    saveBtn.disabled = false;
  }

  document.addEventListener("keydown", function (ev) {
    var d;
    if (typing(ev)) return;
    d = dirFromKey(ev.key);
    if (d) {
      ev.preventDefault();
      turn(d[0], d[1]);
      return;
    }
    if (ev.key === " " || ev.key === "Spacebar") {
      ev.preventDefault();
      togglePause();
    } else if (ev.key === "Enter") {
      ev.preventDefault();
      start();
    }
  });

  document.querySelector(".pad").addEventListener("click", function (ev) {
    var name = ev.target.getAttribute("data-dir");
    if (name === "up") turn(0, -1);
    else if (name === "down") turn(0, 1);
    else if (name === "left") turn(-1, 0);
    else if (name === "right") turn(1, 0);
  });

  startBtn.addEventListener("click", start);
  pauseBtn.addEventListener("click", togglePause);
  scoreForm.addEventListener("submit", saveScore);

  best = 0;
  saved = false;
  timer = 0;
  reset();
  renderBoard();
  loadBoard();
})();
