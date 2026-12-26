// The only bridge between the page and the system.
const { contextBridge, ipcRenderer } = require("electron");
contextBridge.exposeInMainWorld("desktop", Object.fromEntries(["run", "open", "save", "copy", "about", "quit"].map((name) => [name, (...args) => ipcRenderer.invoke(name, ...args)])));
