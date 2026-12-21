(function () {
  var USER = "admin";
  var PASS = "admin";
  var KEY = "floppy-blog-admin";
  var TOKEN_KEY = "floppy-blog-write";
  var state = { title: "Floppy Blog", posts: [] };
  var dirty = false;
  var busy = false;

  var statusEl = document.getElementById("status");
  var hintEl = document.getElementById("disk-hint");
  var viewEl = document.getElementById("view");
  var editorEl = document.getElementById("editor");
  var titleEl = document.getElementById("blog-title");
  var loginDlg = document.getElementById("login-dialog");
  var loginErr = document.getElementById("login-error");
  var saveBtn = document.getElementById("btn-save");

  function setStatus(text, isError) {
    statusEl.textContent = text;
    statusEl.className = isError ? "status error" : "status";
  }

  function loggedIn() {
    return sessionStorage.getItem(KEY) === "1";
  }

  function writeToken() {
    return sessionStorage.getItem(TOKEN_KEY) || "";
  }

  function setAuth(on, token) {
    if (on) {
      sessionStorage.setItem(KEY, "1");
      if (token) sessionStorage.setItem(TOKEN_KEY, token);
    } else {
      sessionStorage.removeItem(KEY);
      sessionStorage.removeItem(TOKEN_KEY);
    }
    document.getElementById("btn-login").hidden = on;
    document.getElementById("btn-logout").hidden = !on;
    editorEl.hidden = !on;
    render();
  }

  function sample() {
    return {
      title: "Floppy Blog",
      posts: [
        {
          id: 1,
          title: "Welcome to the floppy",
          date: "2026-12-20",
          body: "This small blog lives on the floppy. Reading works without login. To edit: admin / admin."
        },
        {
          id: 2,
          title: "Save only with the button",
          date: "2026-12-20",
          body: "Changes stay in the browser first. Only Save writes them three times to the floppy."
        }
      ]
    };
  }

  function nextId() {
    var max = 0;
    state.posts.forEach(function (p) {
      if (p.id > max) max = p.id;
    });
    return max + 1;
  }

  function today() {
    return new Date().toISOString().slice(0, 10);
  }

  function escapeHtml(s) {
    return String(s).replace(/[&<>"']/g, function (c) {
      return ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c];
    });
  }

  function render() {
    titleEl.textContent = state.title;
    document.title = state.title;
    if (!state.posts.length) {
      viewEl.innerHTML = "<p>No posts yet.</p>";
    } else {
      viewEl.innerHTML = state.posts.map(function (p) {
        return "<article><p class=\"meta\"><time>" + escapeHtml(p.date) +
          "</time></p><h2>" + escapeHtml(p.title) + "</h2><p>" +
          escapeHtml(p.body) + "</p></article>";
      }).join("");
    }
    if (loggedIn()) {
      document.getElementById("edit-list").innerHTML = state.posts.map(function (p) {
        return "<li><span>" + escapeHtml(p.title) + "</span><span>" +
          "<button type=\"button\" data-edit=\"" + escapeHtml(p.id) + "\">Edit</button> " +
          "<button type=\"button\" data-del=\"" + escapeHtml(p.id) + "\">Delete</button></span></li>";
      }).join("");
    }
  }

  function fillForm(post) {
    document.getElementById("post-id").value = post ? String(post.id) : "";
    document.getElementById("post-title").value = post ? post.title : "";
    document.getElementById("post-body").value = post ? post.body : "";
  }

  async function decodeBlob(buf) {
    var bytes = new Uint8Array(buf);
    if (bytes.length >= 2 && bytes[0] === 0x1f && bytes[1] === 0x8b &&
        typeof DecompressionStream === "function") {
      var stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"));
      bytes = new Uint8Array(await new Response(stream).arrayBuffer());
    }
    return JSON.parse(new TextDecoder().decode(bytes));
  }

  async function encodeBlob(obj) {
    var raw = new TextEncoder().encode(JSON.stringify(obj));
    if (typeof CompressionStream !== "function") return raw;
    var stream = new Blob([raw]).stream().pipeThrough(new CompressionStream("gzip"));
    return new Uint8Array(await new Response(stream).arrayBuffer());
  }

  async function load() {
    setStatus("Reading floppy …");
    try {
      var res = await fetch("/db/blog");
      if (res.status === 404) {
        state = sample();
        dirty = true;
        setStatus("No saved blog. Sample content loaded.");
        render();
        return;
      }
      if (!res.ok) throw new Error("Read failed");
      state = await decodeBlob(await res.arrayBuffer());
      if (!state || !Array.isArray(state.posts)) throw new Error("Invalid data");
      dirty = false;
      setStatus("Blog loaded.");
      render();
    } catch (err) {
      state = sample();
      setStatus("Load failed: " + err.message, true);
      render();
    }
  }

  async function save() {
    if (!loggedIn() || busy) return;
    busy = true;
    saveBtn.disabled = true;
    hintEl.hidden = true;
    setStatus("Writing floppy …");
    try {
      var body = await encodeBlob(state);
      var headers = { "Content-Type": "application/octet-stream" };
      if (writeToken()) headers.Authorization = "Bearer " + writeToken();
      var res = await fetch("/db/blog", {
        method: "PUT",
        headers: headers,
        body: body
      });
      if (!res.ok) throw new Error("Save failed (" + res.status + ")");
      dirty = false;
      setStatus("Saved.");
      hintEl.hidden = false;
      hintEl.textContent = "Write finished. Remove the floppy or set write-protect only after the LED is off.";
    } catch (err) {
      setStatus(err.message, true);
    }
    busy = false;
    saveBtn.disabled = false;
  }

  document.getElementById("btn-login").addEventListener("click", function () {
    loginErr.hidden = true;
    document.getElementById("login-form").reset();
    loginDlg.showModal();
  });

  document.getElementById("login-form").addEventListener("submit", function (ev) {
    var submitter = ev.submitter;
    if (submitter && submitter.value === "cancel") return;
    ev.preventDefault();
    var user = document.getElementById("login-user").value;
    var pass = document.getElementById("login-pass").value;
    if (user === USER && pass === PASS) {
      loginDlg.close();
      setAuth(true, pass);
      setStatus(dirty ? "Logged in. Unsaved changes." : "Logged in.");
    } else {
      loginErr.hidden = false;
    }
  });

  document.getElementById("btn-logout").addEventListener("click", function () {
    setAuth(false);
    setStatus(dirty ? "Logged out. Unsaved changes stay in the browser." : "Logged out.");
  });

  document.getElementById("btn-new").addEventListener("click", function () {
    fillForm(null);
  });

  document.getElementById("post-form").addEventListener("submit", function (ev) {
    ev.preventDefault();
    if (!loggedIn()) return;
    var id = document.getElementById("post-id").value;
    var title = document.getElementById("post-title").value.trim();
    var body = document.getElementById("post-body").value.trim();
    if (!title || !body) return;
    if (id) {
      state.posts.forEach(function (p) {
        if (String(p.id) === id) {
          p.title = title;
          p.body = body;
        }
      });
    } else {
      state.posts.unshift({ id: nextId(), title: title, body: body, date: today() });
    }
    dirty = true;
    fillForm(null);
    render();
    setStatus("Change applied. Not yet on the floppy.");
  });

  document.getElementById("edit-list").addEventListener("click", function (ev) {
    var edit = ev.target.getAttribute("data-edit");
    var del = ev.target.getAttribute("data-del");
    if (edit) {
      state.posts.forEach(function (p) {
        if (String(p.id) === edit) fillForm(p);
      });
    }
    if (del) {
      state.posts = state.posts.filter(function (p) { return String(p.id) !== del; });
      dirty = true;
      fillForm(null);
      render();
      setStatus("Post removed. Not yet on the floppy.");
    }
  });

  saveBtn.addEventListener("click", save);

  setAuth(loggedIn(), writeToken());
  load();
})();
