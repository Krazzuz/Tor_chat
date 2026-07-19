const { test, describe, it } = require('node:test');
const assert = require('node:assert');
const fs = require('node:fs');
const path = require('node:path');

// Mock the browser environment
const elements = {};

function createMockElement(idOrClass) {
  return {
    id: idOrClass,
    className: idOrClass,
    innerHTML: '',
    textContent: '',
    value: '',
    disabled: false,
    style: {},
    dataset: {},
    classList: {
      add: function(cls) { this[cls] = true; },
      remove: function(cls) { this[cls] = false; },
      contains: function(cls) { return !!this[cls]; }
    },
    addEventListener: () => {},
    appendChild: () => {},
    querySelectorAll: () => [],
    querySelector: () => createMockElement('sub-element'),
    focus: () => {}
  };
}

global.window = {
  location: { host: 'localhost' },
  addEventListener: () => {}
};

global.localStorage = {
  getItem: () => null,
  setItem: () => {},
  removeItem: () => {}
};

global.WebSocket = class {
  constructor(url, protocol) {
    this.url = url;
    this.protocol = protocol;
    this.readyState = 0;
  }
  send() {}
};
global.WebSocket.OPEN = 1;

global.setInterval = () => {};
global.setTimeout = () => {};

global.Notification = class {
  static permission = 'granted';
  static requestPermission(callback) {
    if (callback) callback('granted');
    return Promise.resolve('granted');
  }
};

global.document = {
  getElementById: (id) => {
    if (!elements[id]) {
      elements[id] = createMockElement(id);
    }
    return elements[id];
  },
  querySelector: (sel) => {
    if (!elements[sel]) {
      elements[sel] = createMockElement(sel);
    }
    return elements[sel];
  },
  createElement: (tag) => {
    return createMockElement(tag);
  },
  hasFocus: () => true,
  hidden: false
};

// Mock library classes
global.QRCode = class {
  constructor() {}
};
global.QRCode.CorrectLevel = { M: 1 };

global.Html5Qrcode = class {
  constructor() {}
  start() { return Promise.resolve(); }
  stop() { return Promise.resolve(); }
  clear() {}
  scanFile() { return Promise.resolve(); }
};

// Load app.js scripts into the global context with some exposure of internal state for testing
const jsDir = path.resolve(__dirname, '../web/js');
const files = [
  'ui.js',
  'state.js',
  'utils.js',
  'contacts.js',
  'chat.js',
  'groups.js',
  'qr.js',
  'notifications.js',
  'network.js'
];
let appJsContent = files.map(file => fs.readFileSync(path.join(jsDir, file), 'utf8')).join('\n');

// Expose block-scoped variables to the global scope for test access
appJsContent = appJsContent
  .replace(/\bconst\s+contacts\s*=\s*\[\]\s*;/, 'global.contacts = [];')
  .replace(/\bconst\s+groups\s*=\s*\[\]\s*;/, 'global.groups = [];')
  .replace(/\blet\s+activePeerOnion\s*=\s*null\s*;/, 'global.activePeerOnion = null;')
  .replace(/\blet\s+activeGroupId\s*=\s*null\s*;/, 'global.activeGroupId = null;')
  .replace(/\bconst\s+onlineStatuses\s*=\s*\{\}\s*;/, 'global.onlineStatuses = {};');

// Evaluate app.js in global context
eval(appJsContent);

describe('app.js unit tests', () => {
  it('should escape HTML strings correctly using escHtml', () => {
    assert.strictEqual(escHtml('<div>&hello</div>'), '&lt;div&gt;&amp;hello&lt;/div&gt;');
    assert.strictEqual(escHtml('foo'), 'foo');
    assert.strictEqual(escHtml('a < b > c'), 'a &lt; b &gt; c');
  });

  it('should validate onion addresses correctly using getValidOnionAddress', () => {
    // Valid v2 onion address (16 chars)
    assert.strictEqual(getValidOnionAddress('abcdefghijklmnop.onion'), 'abcdefghijklmnop.onion');
    assert.strictEqual(getValidOnionAddress('HTTP://abcdefghijklmnop.onion'), 'abcdefghijklmnop.onion');
    assert.strictEqual(getValidOnionAddress('abcdefghijklmnop.onion:8080/path'), 'abcdefghijklmnop.onion');

    // Valid v3 onion address (56 chars)
    const v3Onion = 'abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx.onion';
    assert.strictEqual(getValidOnionAddress(v3Onion), v3Onion.toLowerCase());

    // Invalid onion addresses
    assert.strictEqual(getValidOnionAddress(''), null);
    assert.strictEqual(getValidOnionAddress(null), null);
    assert.strictEqual(getValidOnionAddress('abcdefghijklmno.onion'), null); // 15 chars
    assert.strictEqual(getValidOnionAddress('abcdefghijklmnopq.onion'), null); // 17 chars
    assert.strictEqual(getValidOnionAddress('abcdefghijklmnop.com'), null); // wrong tld
  });

  it('should find contact in global contacts list', () => {
    // Clear contacts array
    contacts.length = 0;
    contacts.push({ name: 'Alice', onion: 'abcdefghijklmnop.onion' });
    contacts.push({ name: 'Bob', onion: 'bcdefghijklmnopq.onion' });

    assert.deepStrictEqual(findContact('abcdefghijklmnop.onion'), { name: 'Alice', onion: 'abcdefghijklmnop.onion' });
    assert.deepStrictEqual(findContact('bcdefghijklmnopq.onion'), { name: 'Bob', onion: 'bcdefghijklmnopq.onion' });
    assert.strictEqual(findContact('nonexistent.onion'), undefined);
  });

  it('should select peer and update activePeerOnion and elements', () => {
    contacts.length = 0;
    contacts.push({ name: 'Alice', onion: 'abcdefghijklmnop.onion' });

    selectPeer('abcdefghijklmnop.onion', 'Alice');

    assert.strictEqual(activePeerOnion, 'abcdefghijklmnop.onion');
    assert.strictEqual(activeGroupId, null);

    const chatHeaderElement = document.getElementById('chat-header');
    assert.strictEqual(chatHeaderElement.textContent, 'Chat with Alice');

    const inputRowElement = document.getElementById('input-row');
    assert.strictEqual(inputRowElement.style.display, 'flex');

    const statusElement = document.getElementById('status');
    assert.strictEqual(statusElement.textContent, 'Selected: Alice');
  });

  it('should format status changes correctly in setStatus', () => {
    const statusDotElement = document.querySelector('.status-dot');

    setStatus('Connected to Tor');
    assert.strictEqual(statusDotElement.style.backgroundColor, 'var(--color-primary)');

    setStatus('Dialing peer...');
    assert.strictEqual(statusDotElement.style.backgroundColor, '#f59e0b');

    setStatus('Connection failed');
    assert.strictEqual(statusDotElement.style.backgroundColor, '#ef4444');
  });
});
