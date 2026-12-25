#include "acquisition/js_dom_shim.hpp"

namespace nexus::acquisition {

const char* js_dom_shim_source() {
return R"JS(
(function (global) {
  "use strict";

  var VOID = { area:1, base:1, br:1, col:1, embed:1, hr:1, img:1, input:1, link:1, meta:1, param:1, source:1, track:1, wbr:1 };
  var RAWTEXT = { script:1, style:1 };

  function decodeEntities(s) {
    if (s.indexOf("&") < 0) return s;
    return s.replace(/&(#x[0-9a-fA-F]+|#\d+|[a-zA-Z][a-zA-Z0-9]*);/g, function (m, body) {
      if (body.charAt(0) === "#") {
        var code = (body.charAt(1) === "x" || body.charAt(1) === "X")
          ? parseInt(body.slice(2), 16) : parseInt(body.slice(1), 10);
        if (!isFinite(code) || code <= 0 || code > 0x10FFFF) return m;
        try { return String.fromCodePoint(code); } catch (e) { return m; }
      }
      switch (body) {
        case "amp": return "&";
        case "lt": return "<";
        case "gt": return ">";
        case "quot": return '"';
        case "apos": return "'";
        case "nbsp": return " ";
        case "aacute": return "\u00e1";
        case "eacute": return "\u00e9";
        case "iacute": return "\u00ed";
        case "oacute": return "\u00f3";
        case "uacute": return "\u00fa";
        case "ntilde": return "\u00f1";
        case "uuml": return "\u00fc";
        case "euro": return "\u20ac";
        case "mdash": return "\u2014";
        case "ndash": return "\u2013";
        case "hellip": return "\u2026";
        case "laquo": return "\u00ab";
        case "raquo": return "\u00bb";
        default: return m;
      }
    });
  }

  function escapeText(s) {
    return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  }
  function escapeAttr(s) {
    return String(s).replace(/&/g, "&amp;").replace(/"/g, "&quot;").replace(/</g, "&lt;");
  }

  // ---------------------------------------------------------------- nodes ---

  function Node(nodeType, doc) {
    this.nodeType = nodeType;
    this.ownerDocument = doc;
    this.childNodes = [];
    this.parentNode = null;
  }

  Node.prototype.appendChild = function (n) {
    if (!n) return n;
    if (n.nodeType === 11) {
      while (n.childNodes.length) this.appendChild(n.childNodes[0]);
      return n;
    }
    if (n.parentNode) n.parentNode.removeChild(n);
    n.parentNode = this;
    this.childNodes.push(n);
    return n;
  };
  Node.prototype.insertBefore = function (n, ref) {
    if (!ref) return this.appendChild(n);
    var i = this.childNodes.indexOf(ref);
    if (i < 0) return this.appendChild(n);
    if (n.parentNode) n.parentNode.removeChild(n);
    n.parentNode = this;
    this.childNodes.splice(i, 0, n);
    return n;
  };
  Node.prototype.removeChild = function (n) {
    var i = this.childNodes.indexOf(n);
    if (i >= 0) { this.childNodes.splice(i, 1); n.parentNode = null; }
    return n;
  };
  Node.prototype.replaceChild = function (n, old) {
    this.insertBefore(n, old);
    this.removeChild(old);
    return old;
  };
  Node.prototype.contains = function (n) {
    while (n) { if (n === this) return true; n = n.parentNode; }
    return false;
  };
  Object.defineProperty(Node.prototype, "firstChild", { get: function () { return this.childNodes[0] || null; } });
  Object.defineProperty(Node.prototype, "lastChild", { get: function () { return this.childNodes[this.childNodes.length - 1] || null; } });
  Object.defineProperty(Node.prototype, "nextSibling", {
    get: function () {
      if (!this.parentNode) return null;
      var a = this.parentNode.childNodes, i = a.indexOf(this);
      return i < 0 ? null : (a[i + 1] || null);
    }
  });
  Object.defineProperty(Node.prototype, "previousSibling", {
    get: function () {
      if (!this.parentNode) return null;
      var a = this.parentNode.childNodes, i = a.indexOf(this);
      return i <= 0 ? null : (a[i - 1] || null);
    }
  });
  Object.defineProperty(Node.prototype, "children", {
    get: function () {
      var out = [];
      for (var i = 0; i < this.childNodes.length; i++)
        if (this.childNodes[i].nodeType === 1) out.push(this.childNodes[i]);
      return out;
    }
  });
  Object.defineProperty(Node.prototype, "textContent", {
    get: function () {
      var out = "";
      for (var i = 0; i < this.childNodes.length; i++) {
        var c = this.childNodes[i];
        if (c.nodeType === 3) out += c.data;
        else if (c.nodeType === 1) out += c.textContent;
      }
      return out;
    },
    set: function (v) {
      this.childNodes.length = 0;
      if (v !== null && v !== undefined && String(v) !== "")
        this.appendChild(this.ownerDocument.createTextNode(String(v)));
    }
  });

  function TextNode(data, doc) {
    Node.call(this, 3, doc);
    this.data = String(data);
  }
  TextNode.prototype = Object.create(Node.prototype);
  TextNode.prototype.constructor = TextNode;
  Object.defineProperty(TextNode.prototype, "nodeValue", {
    get: function () { return this.data; },
    set: function (v) { this.data = String(v); }
  });

  // ------------------------------------------------------------- selectors --

  function parseCompound(s) {
    var spec = { tag: null, id: null, classes: [], attrs: [] };
    if (!s) return spec;
    var i = 0, n = s.length;
    var m = /^([a-zA-Z][^\s#.\[\]>]*)/.exec(s);
    if (m) { spec.tag = m[1].toUpperCase(); i = m[0].length; }
    while (i < n) {
      var c = s.charAt(i);
      if (c === "#") {
        var r = /^#([^\s#.\[\]>]+)/.exec(s.slice(i));
        if (!r) { i++; continue; }
        spec.id = r[1]; i += r[0].length;
      } else if (c === ".") {
        var r2 = /^\.([^\s#.\[\]>]+)/.exec(s.slice(i));
        if (!r2) { i++; continue; }
        spec.classes.push(r2[1]); i += r2[0].length;
      } else if (c === "[") {
        var end = s.indexOf("]", i);
        if (end < 0) break;
        var inner = s.slice(i + 1, end);
        var eq = inner.indexOf("=");
        if (eq < 0) spec.attrs.push({ name: inner.trim(), value: null });
        else spec.attrs.push({
          name: inner.slice(0, eq).trim(),
          value: inner.slice(eq + 1).trim().replace(/^["']/, "").replace(/["']$/, "")
        });
        i = end + 1;
      } else {
        i++;
      }
    }
    return spec;
  }

  function matchesCompound(el, spec) {
    if (!el || el.nodeType !== 1) return false;
    if (spec.tag && el.tagName !== spec.tag) return false;
    if (spec.id !== null && el.id !== spec.id) return false;
    if (spec.classes.length) {
      var cls = String(el.className || "").split(/\s+/);
      for (var i = 0; i < spec.classes.length; i++)
        if (cls.indexOf(spec.classes[i]) < 0) return false;
    }
    for (var j = 0; j < spec.attrs.length; j++) {
      var a = spec.attrs[j];
      if (!el.hasAttribute(a.name)) return false;
      if (a.value !== null && el.getAttribute(a.name) !== a.value) return false;
    }
    return true;
  }

  function tokenizeSelector(sel) {
    var out = [], i = 0, n = sel.length;
    while (i < n) {
      while (i < n && /\s/.test(sel.charAt(i))) i++;
      if (i >= n) break;
      if (sel.charAt(i) === ">") { out.push(">"); i++; continue; }
      var start = i, depth = 0, quote = null;
      while (i < n) {
        var c = sel.charAt(i);
        if (quote) { if (c === quote) quote = null; }
        else if (c === '"' || c === "'") quote = c;
        else if (c === "[") depth++;
        else if (c === "]") depth--;
        else if (depth === 0 && (c === " " || c === ">" || /\s/.test(c))) break;
        i++;
      }
      out.push(sel.slice(start, i));
    }
    return out;
  }

  function matchesComplex(el, sel) {
    var toks = tokenizeSelector(sel);
    var steps = [], pending = null;
    for (var i = 0; i < toks.length; i++) {
      if (toks[i] === ">") { pending = ">"; continue; }
      steps.push({ spec: parseCompound(toks[i]), comb: pending === ">" ? ">" : (steps.length ? " " : null) });
      pending = null;
    }
    if (!steps.length) return false;
    function matchAt(node, idx) {
      if (!node || node.nodeType !== 1) return false;
      if (!matchesCompound(node, steps[idx].spec)) return false;
      if (idx === 0) return true;
      if (steps[idx].comb === ">") return matchAt(node.parentNode, idx - 1);
      var p = node.parentNode;
      while (p && p.nodeType === 1) {
        if (matchAt(p, idx - 1)) return true;
        p = p.parentNode;
      }
      return false;
    }
    // Right-to-left; a trailing test keeps the common single-step case cheap.
    return matchAt(el, steps.length - 1);
  }

  function matchesSelector(el, sel) {
    var parts = String(sel).split(",");
    for (var i = 0; i < parts.length; i++) {
      var one = parts[i].trim();
      if (one && matchesComplex(el, one)) return true;
    }
    return false;
  }

  // ------------------------------------------------------------- elements ---

  function Element(tag, doc) {
    Node.call(this, 1, doc);
    this.localName = String(tag || "div").toLowerCase();
    this.tagName = this.localName.toUpperCase();
    this._attrs = {};
    this._listeners = {};
    this._style = {};
    var self = this;
    this.style = new Proxy(this._style, {
      set: function (t, k, v) { t[k] = v; self._syncStyle(); return true; },
      get: function (t, k) {
        if (k === "setProperty") return function (n, v) { t[n] = v; self._syncStyle(); };
        if (k === "removeProperty") return function (n) { delete t[n]; self._syncStyle(); };
        if (k === "cssText") return self._attrs.style || "";
        return t[k];
      }
    });
    this.classList = {
      add: function () {
        var s = String(self.className || "").split(/\s+/).filter(Boolean);
        for (var i = 0; i < arguments.length; i++) if (s.indexOf(arguments[i]) < 0) s.push(arguments[i]);
        self.className = s.join(" ");
      },
      remove: function () {
        var s = String(self.className || "").split(/\s+/).filter(Boolean);
        for (var i = 0; i < arguments.length; i++) {
          var k = s.indexOf(arguments[i]);
          if (k >= 0) s.splice(k, 1);
        }
        self.className = s.join(" ");
      },
      contains: function (c) { return String(self.className || "").split(/\s+/).indexOf(c) >= 0; },
      toggle: function (c) {
        if (this.contains(c)) { this.remove(c); return false; }
        this.add(c); return true;
      }
    };
  }
  Element.prototype = Object.create(Node.prototype);
  Element.prototype.constructor = Element;

  Element.prototype._syncStyle = function () {
    var parts = [];
    for (var k in this._style) {
      if (Object.prototype.hasOwnProperty.call(this._style, k) && this._style[k] !== null && this._style[k] !== undefined && this._style[k] !== "")
        parts.push(k.replace(/[A-Z]/g, function (m) { return "-" + m.toLowerCase(); }) + ": " + this._style[k]);
    }
    if (parts.length) this._attrs.style = parts.join("; ");
    else delete this._attrs.style;
  };

  Element.prototype.getAttribute = function (n) {
    var k = String(n).toLowerCase();
    return Object.prototype.hasOwnProperty.call(this._attrs, k) ? this._attrs[k] : null;
  };
  Element.prototype.setAttribute = function (n, v) {
    this._attrs[String(n).toLowerCase()] = String(v);
  };
  Element.prototype.removeAttribute = function (n) { delete this._attrs[String(n).toLowerCase()]; };
  Element.prototype.hasAttribute = function (n) {
    return Object.prototype.hasOwnProperty.call(this._attrs, String(n).toLowerCase());
  };
  Object.defineProperty(Element.prototype, "id", {
    get: function () { return this._attrs.id || ""; },
    set: function (v) { this._attrs.id = String(v); }
  });
  Object.defineProperty(Element.prototype, "className", {
    get: function () { return this._attrs["class"] || ""; },
    set: function (v) { this._attrs["class"] = String(v); }
  });
  Object.defineProperty(Element.prototype, "href", {
    get: function () { return this._attrs.href || ""; },
    set: function (v) { this._attrs.href = String(v); }
  });
  Object.defineProperty(Element.prototype, "src", {
    get: function () { return this._attrs.src || ""; },
    set: function (v) { this._attrs.src = String(v); }
  });
  Object.defineProperty(Element.prototype, "dataset", {
    get: function () {
      var out = {};
      for (var k in this._attrs) {
        if (k.indexOf("data-") === 0)
          out[k.slice(5).replace(/-([a-z])/g, function (m, c) { return c.toUpperCase(); })] = this._attrs[k];
      }
      return out;
    }
  });
  Object.defineProperty(Element.prototype, "innerHTML", {
    get: function () {
      var out = "";
      for (var i = 0; i < this.childNodes.length; i++) out += serialize(this.childNodes[i]);
      return out;
    },
    set: function (v) {
      this.childNodes.length = 0;
      parseHTMLInto(String(v), this, this.ownerDocument);
    }
  });
  Object.defineProperty(Element.prototype, "outerHTML", {
    get: function () { return serialize(this); }
  });

  Element.prototype.appendChild = function (n) {
    var r = Node.prototype.appendChild.call(this, n);
    this._scanInlineScript && this._scanInlineScript();
    return r;
  };
  Element.prototype.append = function () {
    for (var i = 0; i < arguments.length; i++) this.appendChild(arguments[i]);
  };
  Element.prototype.remove = function () { if (this.parentNode) this.parentNode.removeChild(this); };
  Element.prototype.getElementsByTagName = function (t) { return collect(this, function (e) { return t === "*" || e.tagName === String(t).toUpperCase(); }); };
  Element.prototype.getElementsByClassName = function (c) {
    return collect(this, function (e) { return String(e.className || "").split(/\s+/).indexOf(c) >= 0; });
  };
  Element.prototype.querySelector = function (s) {
    var all = this.querySelectorAll(s);
    return all.length ? all[0] : null;
  };
  Element.prototype.querySelectorAll = function (s) { return collect(this, function (e) { return matchesSelector(e, s); }); };
  Element.prototype.matches = function (s) { return matchesSelector(this, s); };
  Element.prototype.closest = function (s) {
    var n = this;
    while (n && n.nodeType === 1) { if (matchesSelector(n, s)) return n; n = n.parentNode; }
    return null;
  };
  Element.prototype.addEventListener = function (type, fn) {
    (this._listeners[type] = this._listeners[type] || []).push(fn);
  };
  Element.prototype.removeEventListener = function (type, fn) {
    var a = this._listeners[type];
    if (!a) return;
    var i = a.indexOf(fn);
    if (i >= 0) a.splice(i, 1);
  };
  Element.prototype.dispatchEvent = function (ev) {
    var type = typeof ev === "string" ? ev : ev.type;
    var a = this._listeners[type] || [];
    for (var i = 0; i < a.length; i++) {
      try { a[i].call(this, typeof ev === "string" ? { type: type, target: this } : ev); } catch (e) {}
    }
    return true;
  };
  Element.prototype.click = function () { this.dispatchEvent({ type: "click", target: this }); };

  function collect(root, pred) {
    var out = [];
    function walk(n) {
      for (var i = 0; i < n.childNodes.length; i++) {
        var c = n.childNodes[i];
        if (c.nodeType === 1) {
          if (pred(c)) out.push(c);
          walk(c);
        }
      }
    }
    walk(root);
    return out;
  }

  // ------------------------------------------------------------------ doc ---

  function Document() {
    Node.call(this, 9, this);
    this.documentElement = null;
    this.head = null;
    this.body = null;
  }
  Document.prototype = Object.create(Node.prototype);
  Document.prototype.constructor = Document;
  Document.prototype.createElement = function (t) { return new Element(t, this); };
  Document.prototype.createTextNode = function (t) { return new TextNode(t, this); };
  Document.prototype.createDocumentFragment = function () {
    var f = new Node(11, this);
    return f;
  };
  Document.prototype.getElementById = function (id) {
    var all = collect(this, function (e) { return e.id === id; });
    return all.length ? all[0] : null;
  };
  Document.prototype.getElementsByTagName = function (t) {
    return collect(this, function (e) { return t === "*" || e.tagName === String(t).toUpperCase(); });
  };
  Document.prototype.getElementsByClassName = function (c) {
    return collect(this, function (e) { return String(e.className || "").split(/\s+/).indexOf(c) >= 0; });
  };
  Document.prototype.querySelector = function (s) {
    var all = collect(this, function (e) { return matchesSelector(e, s); });
    return all.length ? all[0] : null;
  };
  Document.prototype.querySelectorAll = function (s) { return collect(this, function (e) { return matchesSelector(e, s); }); };
  Document.prototype.write = function (html) {
    if (!this.body) return;
    parseHTMLInto(String(html), this.body, this);
  };
  Document.prototype.writeln = function (html) {
    this.write(String(html) + "\n");
  };
  Document.prototype.__load = function (html) {
    this.childNodes.length = 0;
    parseHTMLInto(String(html), this, this);
    this._wire();
  };
  Document.prototype._wire = function () {
    this.documentElement = this.querySelector("html");
    if (!this.documentElement) {
      this.documentElement = this.createElement("html");
      var moved = this.childNodes.slice();
      this.childNodes.length = 0;
      this.appendChild(this.documentElement);
      for (var i = 0; i < moved.length; i++) this.documentElement.appendChild(moved[i]);
    }
    this.head = this.querySelector("head");
    this.body = this.querySelector("body");
    if (!this.head) {
      this.head = this.createElement("head");
      this.documentElement.insertBefore(this.head, this.documentElement.firstChild);
    }
    if (!this.body) {
      this.body = this.createElement("body");
      var kids = this.documentElement.childNodes.slice();
      for (var j = 0; j < kids.length; j++) {
        if (kids[j] !== this.head) this.body.appendChild(kids[j]);
      }
      this.documentElement.appendChild(this.body);
    }
  };

  // -------------------------------------------------------- HTML parsing ----

  function parseAttrs(s) {
    var out = {}, re = /([^\s=\/]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g, m;
    while ((m = re.exec(s))) {
      var name = m[1].toLowerCase();
      var val = m[2] !== undefined ? m[2] : (m[3] !== undefined ? m[3] : (m[4] !== undefined ? m[4] : ""));
      if (name) out[name] = decodeEntities(val);
    }
    return out;
  }

  function parseHTMLInto(html, container, doc) {
    var i = 0, n = html.length, stack = [container];
    function pushText(t) {
      if (!t) return;
      stack[stack.length - 1].appendChild(doc.createTextNode(decodeEntities(t)));
    }
    while (i < n) {
      var lt = html.indexOf("<", i);
      if (lt < 0) { pushText(html.slice(i)); break; }
      if (lt > i) pushText(html.slice(i, lt));
      i = lt;
      if (html.substr(i, 4) === "<!--") {
        var endc = html.indexOf("-->", i + 4);
        i = endc < 0 ? n : endc + 3;
        continue;
      }
      if (html.substr(i, 2) === "<!") {
        var endd = html.indexOf(">", i);
        i = endd < 0 ? n : endd + 1;
        continue;
      }
      if (html.substr(i, 2) === "</") {
        var endt = html.indexOf(">", i);
        if (endt < 0) break;
        var closeName = html.slice(i + 2, endt).trim().toLowerCase();
        i = endt + 1;
        for (var s = stack.length - 1; s > 0; s--) {
          if (stack[s].localName === closeName) { stack.length = s; break; }
        }
        continue;
      }
      var end = html.indexOf(">", i);
      if (end < 0) break;
      var raw = html.slice(i + 1, end);
      var selfClose = /\/\s*$/.test(raw);
      if (selfClose) raw = raw.replace(/\/\s*$/, "");
      var m = /^([a-zA-Z][^\s\/>]*)/.exec(raw);
      if (!m) { i = end + 1; continue; }
      var tag = m[1].toLowerCase();
      var attrs = parseAttrs(raw.slice(m[0].length));
      var el = doc.createElement(tag);
      for (var k in attrs) if (Object.prototype.hasOwnProperty.call(attrs, k)) el.setAttribute(k, attrs[k]);
      stack[stack.length - 1].appendChild(el);
      i = end + 1;
      if (RAWTEXT[tag]) {
        var closeTag = "</" + tag;
        var closeIdx = html.toLowerCase().indexOf(closeTag, i);
        if (closeIdx < 0) closeIdx = n;
        var body = html.slice(i, closeIdx);
        if (body) el.appendChild(doc.createTextNode(body));
        var gt = html.indexOf(">", closeIdx);
        i = gt < 0 ? n : gt + 1;
        continue;
      }
      if (VOID[tag] || selfClose) continue;
      stack.push(el);
    }
  }

  function serialize(node) {
    if (!node) return "";
    if (node.nodeType === 3) return escapeText(node.data);
    if (node.nodeType === 8) return "<!--" + node.data + "-->";
    if (node.nodeType === 9) return node.documentElement ? serialize(node.documentElement) : "";
    if (node.nodeType !== 1) return "";
    var s = "<" + node.localName;
    for (var k in node._attrs) {
      if (Object.prototype.hasOwnProperty.call(node._attrs, k))
        s += " " + k + '="' + escapeAttr(node._attrs[k]) + '"';
    }
    s += ">";
    if (VOID[node.localName]) return s;
    if (RAWTEXT[node.localName]) return s + node.textContent + "</" + node.localName + ">";
    for (var i = 0; i < node.childNodes.length; i++) s += serialize(node.childNodes[i]);
    return s + "</" + node.localName + ">";
  }

  // ----------------------------------------------------------- environment --

  var timers = [];
  var timerSeq = 1;

  function setTimer(fn, ms) {
    var id = timerSeq++;
    timers.push({ id: id, fn: fn, ms: Number(ms) || 0 });
    return id;
  }
  function clearTimer(id) {
    for (var i = 0; i < timers.length; i++) if (timers[i].id === id) { timers.splice(i, 1); return; }
  }

  global.Node = Node;
  global.Element = Element;
  global.TextNode = TextNode;
  global.Document = Document;
  global.document = new Document();
  global.window = global;
  global.self = global;
  global.navigator = { userAgent: "NexusAgent/1.0", language: "es" };
  global.console = { log: function () {}, warn: function () {}, error: function () {}, debug: function () {}, info: function () {} };
  global.setTimeout = setTimer;
  global.setInterval = function () { return setTimer(arguments[0], arguments[1]); };
  global.clearTimeout = clearTimer;
  global.clearInterval = clearTimer;
  global.requestAnimationFrame = function (fn) { return setTimer(fn, 16); };
  global.cancelAnimationFrame = clearTimer;
  global.btoa = function (s) {
    var chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    var out = "", i;
    for (i = 0; i < s.length; i += 3) {
      var a = s.charCodeAt(i), b = i + 1 < s.length ? s.charCodeAt(i + 1) : 0, c = i + 2 < s.length ? s.charCodeAt(i + 2) : 0;
      out += chars.charAt(a >> 2) + chars.charAt(((a & 3) << 4) | (b >> 4)) +
        (i + 1 < s.length ? chars.charAt(((b & 15) << 2) | (c >> 6)) : "=") +
        (i + 2 < s.length ? chars.charAt(c & 63) : "=");
    }
    return out;
  };
  global.atob = function (s) { return ""; };
  global.addEventListener = function () {};
  global.removeEventListener = function () {};
  global.__nexus_flush_timers = function () {
    var pending = timers.slice();
    timers.length = 0;
    for (var i = 0; i < pending.length; i++) {
      try { if (typeof pending[i].fn === "function") pending[i].fn(); } catch (e) {}
    }
    return pending.length;
  };
  global.__nexus_resolve_url = function (u) {
    if (/^https?:\/\//i.test(u)) return u;
    return global.__nexus_http_resolve(u);
  };
  global.fetch = function (url, opts) {
    var target = global.__nexus_resolve_url(String(url));
    var method = (opts && opts.method) ? String(opts.method).toUpperCase() : "GET";
    var body = (opts && opts.body !== undefined && opts.body !== null) ? String(opts.body) : null;
    var text = null, status = 0;
    try {
      var raw = global.__nexus_http_request(method, target, body);
      status = raw ? 200 : 0;
      text = raw === undefined || raw === null ? "" : String(raw);
    } catch (e) {
      text = "";
      status = 0;
    }
    var ok = status >= 200 && status < 300;
    var response = {
      ok: ok, status: status, statusText: ok ? "OK" : "ERROR", url: target,
      text: function () { return Promise.resolve(text); },
      json: function () { try { return Promise.resolve(JSON.parse(text)); } catch (e) { return Promise.reject(e); } },
      arrayBuffer: function () { return Promise.resolve(text); }
    };
    return Promise.resolve(response);
  };
  global.XMLHttpRequest = function () {
    var self = this;
    this.readyState = 0;
    this.status = 0;
    this.responseText = "";
    this.onload = null;
    this.onerror = null;
    this.open = function (method, url) { self._method = method; self._url = url; self.readyState = 1; };
    this.setRequestHeader = function () {};
    this.send = function (body) {
      var raw = null;
      try { raw = global.__nexus_http_request(String(self._method || "GET").toUpperCase(), global.__nexus_resolve_url(String(self._url)), body ? String(body) : null); } catch (e) { raw = null; }
      self.responseText = raw === null || raw === undefined ? "" : String(raw);
      self.status = raw === null || raw === undefined ? 0 : 200;
      self.readyState = 4;
      if (self.status === 200) { if (typeof self.onload === "function") self.onload(); }
      else if (typeof self.onerror === "function") self.onerror();
    };
    this.abort = function () {};
  };
  global.location = { href: "", origin: "", pathname: "/", host: "", hostname: "", protocol: "", search: "", hash: "" };
  global.innerWidth = 1280;
  global.innerHeight = 720;
  global.devicePixelRatio = 1;
  global.localStorage = (function () {
    var store = {};
    return {
      getItem: function (k) { return Object.prototype.hasOwnProperty.call(store, k) ? store[k] : null; },
      setItem: function (k, v) { store[k] = String(v); },
      removeItem: function (k) { delete store[k]; },
      clear: function () { store = {}; }
    };
  })();
})(this);
)JS";
}

const char* js_dom_driver_source() {
return R"JS(
(function (global) {
  "use strict";
  var errors = [];

  global.__nexus_boot = function (html) {
    var doc = global.document;
    doc.__load(html);
    var scripts = doc.querySelectorAll("script");
    var ran = 0;
    for (var i = 0; i < scripts.length; i++) {
      var el = scripts[i];
      var type = String(el.getAttribute("type") || "").toLowerCase();
      if (type && type.indexOf("javascript") < 0 && type.indexOf("ecmascript") < 0 && type !== "module") continue;
      var src = el.getAttribute("src");
      var code = null;
      if (src) {
        try { code = global.__nexus_http_request("GET", global.__nexus_resolve_url(src), null); }
        catch (e) { errors.push("src " + src + ": " + e); continue; }
      } else {
        code = el.textContent;
      }
      if (!code) continue;
      ran++;
      try {
        (0, eval)(String(code));
      } catch (e) {
        errors.push(String(e && e.message ? e.message : e));
      }
    }
    return ran;
  };

  global.__nexus_serialize = function () {
    var doc = global.document;
    if (!doc || !doc.documentElement) return "";
    return doc.documentElement.outerHTML;
  };

  global.__nexus_errors = function () { return errors.join("\n"); };
})(this);
)JS";
}

}  // namespace nexus::acquisition
