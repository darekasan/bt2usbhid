const $ = id => document.getElementById(id);
const devices = new Map();
const deviceRows = new Map();
const diagnostics = new Map();
const batteryLevels = new Map();
const deviceKinds = new Map();
const decoder = new TextDecoder();
let device, busy = false;
const MAX_REGISTERED_DEVICES=8;

function adapterFilter() {
  const params = new URLSearchParams(window.location.search);
  const usbId = (name, fallback) => {
    const value = params.get(name);
    if (value === null) return fallback;
    if (!/^(?:0x)?[0-9a-f]{4}$/i.test(value)) throw Error("USB IDs must contain four hexadecimal digits.");
    return Number.parseInt(value, 16);
  };
  return {vendorId:usbId("vid",0xcafe),productId:usbId("pid",0x4027),usagePage:0xff00,usage:1};
}

function error(message) { $("error").textContent = message; }
function renderBattery(slot) {
  const entry = devices.get(slot);
  const view = deviceRows.get(slot);
  if (!entry || !view) return;
  const reading = batteryLevels.get(slot);
  const text = entry.state === 2 && reading?.address === entry.address &&
    reading.type === entry.type && reading.level <= 100 ? reading.level + "%" : "—";
  if (view.battery.textContent !== text) view.battery.textContent = text;
  view.battery.title = text === "—" ? "Battery level unavailable" : "";
}

const kindIcons = [
  {bit:1, label:"Keyboard", path:"M3 6h18v12H3z M6 9h1m3 0h1m3 0h1m3 0h1 M6 12h1m3 0h1m3 0h1m3 0h1 M7 15h10"},
  {bit:2, label:"Mouse", path:"M12 3c-4 0-7 3-7 7v4a7 7 0 0 0 14 0v-4c0-4-3-7-7-7Z M12 3v8 M5 11h14"},
  {bit:4, label:"Gamepad", path:"M8 6h8a5 5 0 0 1 5 4l1 5c.7 3-2 5-4 3l-3-3H9l-3 3c-2 2-4.7 0-4-3l1-5a5 5 0 0 1 5-4Z M7 9v6m-3-3h6 M16 10h.1 M19 13h.1"},
  {bit:8, label:"Touchpad", path:"M3 4h18v16H3z M6 7h12v10H6z"},
  {bit:0, label:"Unknown device type", path:"M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18Z M9 9a3 3 0 0 1 6 0c0 2-3 2-3 5 M12 17h.1"}
];

function renderDeviceKind(slot) {
  const entry = devices.get(slot);
  const view = deviceRows.get(slot);
  if (!entry || !view) return;
  const reading = deviceKinds.get(slot);
  let kinds = reading?.address === entry.address && reading.type === entry.type ? reading.kinds : 0;
  // Older firmware and previously registered devices can still identify
  // familiar names or a manually selected Apple HID mode.
  if (!kinds) {
    if (entry.magicModel === 3 || entry.magicModel === 4 || entry.magicMode >= 4 || /trackpad|touchpad/i.test(entry.name)) kinds = 8;
    else if (entry.magicModel === 1 || entry.magicModel === 2 || entry.magicMode === 1 || entry.magicMode === 2 || /mouse/i.test(entry.name)) kinds = 2;
    else if (/keyboard|keypad/i.test(entry.name)) kinds = 1;
    else if (/stratus|gamepad|joystick|game controller/i.test(entry.name)) kinds = 4;
  }
  if (view.kinds === kinds) return;
  const icons = kindIcons.filter(icon => kinds ? (kinds & icon.bit) !== 0 : icon.bit === 0);
  view.icons.replaceChildren(...icons.map(icon => {
    const wrapper = document.createElement("span");
    wrapper.className = "device-icon";
    wrapper.title = icon.label;
    wrapper.setAttribute("role", "img");
    wrapper.setAttribute("aria-label", icon.label);
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    svg.setAttribute("aria-hidden", "true");
    const path = document.createElementNS("http://www.w3.org/2000/svg", "path");
    path.setAttribute("d", icon.path);
    svg.append(path);
    wrapper.append(svg);
    return wrapper;
  }));
  view.kinds = kinds;
}

function createDeviceRow(slot, entry) {
  const row = document.createElement("tr");
  const cells = Array.from({length: 5}, () => {
    const cell = document.createElement("td");
    row.append(cell);
    return cell;
  });
  cells[4].className = "battery";
  const nameLayout = document.createElement("div");
  nameLayout.className = "device-name";
  const icons = document.createElement("span");
  icons.className = "device-icons";
  const nameText = document.createElement("span");
  nameLayout.append(icons, nameText);
  cells[0].append(nameLayout);
  const action = document.createElement("td");
  const button = document.createElement("button");
  button.className = "remove";
  button.textContent = "Unpair";
  button.onclick = async () => {
    const current = devices.get(slot);
    if (!current || !window.confirm("Unpair " + (current.name || current.address) + "?")) return;
    const command = new Uint8Array(9);
    command.set([4, slot, current.type]);
    command.set(current.bytes, 3);
    await send(command);
  };
  action.append(button);
  const view = {row, cells, battery: cells[4], icons, nameText, address: entry.address, type: entry.type};
  if (entry.type === 255) {
    const mode = document.createElement("select");
    const labels = ["Auto-detect", "Magic Mouse (1st generation, battery-powered)", "Magic Mouse 2 / USB-C", "Standard HID", "Magic Trackpad (1st generation, Precision Touchpad)", "Magic Trackpad 2 / USB-C (Precision Touchpad)"];
    labels.forEach((label, index) => {
      const option = document.createElement("option");
      option.value = index;
      option.textContent = label;
      mode.append(option);
    });
    mode.value = entry.magicMode;
    view.magicMode = entry.magicMode;
    mode.onchange = async () => {
      const current = devices.get(slot);
      if (!current || deviceRows.get(slot) !== view) return;
      const command = new Uint8Array(10);
      command.set([5, slot, current.type]);
      command.set(current.bytes, 3);
      command[9] = Number(mode.value);
      if (!await send(command) && deviceRows.get(slot) === view) {
        mode.value = devices.get(slot)?.magicMode ?? view.magicMode;
      }
    };
    action.append(mode);
    const detected = document.createElement("small");
    action.append(detected);
    view.mode = mode;
    view.detected = detected;
  }
  row.append(action);
  return view;
}

function renderDevices() {
  const table = $("devices");
  for (const [slot, view] of deviceRows) {
    const entry = devices.get(slot);
    if (!entry || entry.address !== view.address || entry.type !== view.type) {
      view.row.remove();
      deviceRows.delete(slot);
    }
  }
  if (!devices.size) {
    if (!table.children.length || !table.firstElementChild.dataset.empty) {
      const row = document.createElement("tr");
      row.dataset.empty = "true";
      const cell = document.createElement("td");
      cell.colSpan = 6;
      cell.textContent = "No paired devices";
      row.append(cell);
      table.replaceChildren(row);
    }
    return;
  }
  if (table.firstElementChild?.dataset.empty) table.firstElementChild.remove();

  for (const [slot, entry] of [...devices.entries()].sort((a, b) => a[0] - b[0])) {
    let view = deviceRows.get(slot);
    if (!view) {
      view = createDeviceRow(slot, entry);
      const next = [...deviceRows.entries()].filter(([index]) => index > slot)
        .sort((a, b) => a[0] - b[0])[0]?.[1].row;
      table.insertBefore(view.row, next ?? null);
      deviceRows.set(slot, view);
    }
    const values = [entry.name || "Unknown device", entry.address, entry.type === 255 ? "Classic" : "BLE",
      ["Disconnected", "Connecting", "Connected"][entry.state] || "Unknown"];
    values.forEach((value, index) => {
      const cell = index === 0 ? view.nameText : view.cells[index];
      if (cell.textContent !== value) cell.textContent = value;
    });
    if (view.mode) {
      const label = (entry.name || entry.address) + " Apple HID mode";
      if (view.mode.getAttribute("aria-label") !== label) view.mode.setAttribute("aria-label", label);
      // Only apply an actual firmware mode change. Unrelated status updates
      // must not touch the selection while its native dropdown is open.
      if (view.magicMode !== entry.magicMode) {
        if (Number(view.mode.value) !== entry.magicMode) view.mode.value = entry.magicMode;
        view.magicMode = entry.magicMode;
      }
      const models = ["", "Magic Mouse (1st generation) detected", "Magic Mouse 2 / USB-C detected",
        "Magic Trackpad (1st generation) detected", "Magic Trackpad 2 / USB-C detected"];
      const text = models[entry.magicModel] || "";
      if (view.detected.textContent !== text) view.detected.textContent = text;
      view.detected.hidden = !text;
    }
    renderDeviceKind(slot);
    renderBattery(slot);
  }
}

function renderDiagnostics() {
  $("diagnostics").textContent = [...diagnostics.entries()].sort((a,b)=>a[0]-b[0]).map(([seq,line])=>seq+" "+line).join("\n") || "Waiting for connection logs";
}
function receiveDiagnostic(data) {
  const sequence=data.getUint32(10,true);
  if(!sequence || diagnostics.has(sequence))return;
  const raw=new Uint8Array(data.buffer,data.byteOffset+14,49);
  const end=raw.indexOf(0);
  diagnostics.set(sequence,decoder.decode(end<0?raw:raw.subarray(0,end)));
  if(diagnostics.size>512){
    const oldest=Math.min(...diagnostics.keys());
    diagnostics.delete(oldest);
  }
  renderDiagnostics();
}
function renderPin(pin,flags) {
  const confirm=!!(flags&1);
  const fixed=!!(flags&4);
  // Older firmware uses a nonzero number without a display flag for BLE.
  const visible=confirm||!!(flags&2)||fixed||pin!==0;
  const code=visible?String(pin).padStart(fixed?4:6,"0"):"";
  const instructions=confirm
    ?"Verify that the number matches the one on the other device, then select Confirm number."
    :fixed?"Use this PIN if prompted by the other device."
    :"Type this number on the keyboard you are pairing, then press Enter.";
  $("pin").hidden=!visible;
  if($("pinCode").textContent!==code)$("pinCode").textContent=code;
  const message=visible?instructions:"";
  if($("pinInstructions").textContent!==message)$("pinInstructions").textContent=message;
  $("confirm").hidden=!confirm;
  $("confirm").disabled=!confirm;
}

function disconnected() {
  device?.removeEventListener("inputreport", refresh);
  device = undefined;
  devices.clear();batteryLevels.clear();deviceKinds.clear();deviceRows.clear();
  $("connection").textContent = "Disconnected";
  $("status").textContent = "Connect the adapter to view its status.";$("capacity").textContent="";
  renderPin(0,0);
  $("devices").replaceChildren();
  for (const id of ["start","stop","confirm","refreshBattery"]) $(id).disabled = true;
}
function refresh(event) {
  if (event.device !== device || event.reportId !== 1) return;
  try {
    const data = event.data;
    if (data.byteLength < 63 || data.getUint8(0) !== 2) throw Error("Please update the firmware to the latest version.");
    const registered=(data.getUint8(3)>>1)&15;
    $("status").textContent = (data.getUint8(2) ? ((data.getUint8(3)&1) ? "Pairing and connecting" : "Pairing") : "Idle") + " / Connected: " + data.getUint8(1) + " / Paired: " + registered + "/" + MAX_REGISTERED_DEVICES;
    $("capacity").textContent=registered>=MAX_REGISTERED_DEVICES?"All pairing slots are full. Unpair a device before adding another.":"";
    const pin = data.getUint32(5,true);
    const pinFlags = data.getUint8(4);
    renderPin(pin,pinFlags);
    $("start").disabled = !!data.getUint8(2)||registered>=MAX_REGISTERED_DEVICES;
    $("stop").disabled = !data.getUint8(2);
    const slot = data.getUint8(9);
    if(slot===0xff){receiveDiagnostic(data);return;}
    if(slot===0xfe){
      const index=data.getUint8(10);
      if(index>=MAX_REGISTERED_DEVICES)return;
      const level=data.getUint8(11),type=data.getUint8(12);
      const address=Array.from({length:6},(_,i)=>data.getUint8(13+i).toString(16).padStart(2,"0")).join(":");
      const entry=devices.get(index);
      if(entry&&entry.address===address&&entry.type===type){
        const kinds=data.getUint8(19)&15;
        const previousKind=deviceKinds.get(index);
        if(!previousKind||previousKind.kinds!==kinds||previousKind.address!==address||previousKind.type!==type){
          deviceKinds.set(index,{kinds,address,type});
          renderDeviceKind(index);
        }
        const previous=batteryLevels.get(index);
        if(entry.state===2&&(!previous||previous.level!==level||previous.address!==address||previous.type!==type)){
          batteryLevels.set(index,{level,address,type});
          renderBattery(index);
        }
      }
      return;
    }
    if (slot >= MAX_REGISTERED_DEVICES) return;
    if (!data.getUint8(10)) {
      batteryLevels.delete(slot);deviceKinds.delete(slot);
      if (devices.delete(slot)) renderDevices();
      else if (!$("devices").children.length) renderDevices();
      return;
    }
    const bytes = Array.from({length:6},(_,i)=>data.getUint8(13+i));
    const address = bytes.map(b=>b.toString(16).padStart(2,"0")).join(":");
    const nameBytes = new Uint8Array(data.buffer,data.byteOffset+19,44);
    const end = nameBytes.indexOf(0);
    const name = decoder.decode(end < 0 ? nameBytes : nameBytes.subarray(0,end));
    const entry = {address,bytes,name,type:data.getUint8(12),state:data.getUint8(11),magicMode:((data.getUint8(10)>>1)&3)|((data.getUint8(10)>>3)&4),magicModel:((data.getUint8(10)>>3)&3)|((data.getUint8(10)>>4)&4)};
    const old = devices.get(slot);
    if(old&&(old.address!==entry.address||old.type!==entry.type)){batteryLevels.delete(slot);deviceKinds.delete(slot);}
    else if(entry.state!==2)batteryLevels.delete(slot);
    if (!old || old.address!==entry.address || old.name!==entry.name || old.type!==entry.type || old.state!==entry.state || old.magicMode!==entry.magicMode || old.magicModel!==entry.magicModel) {
      devices.set(slot,entry);renderDevices();
    }
  } catch(e) { error(e.message); }
}
$("open").onclick=async()=>{
  try {
    if (!navigator.hid) throw Error("Open this page in a browser that supports WebHID.");
    const [selected]=await navigator.hid.requestDevice({filters:[adapterFilter()]});
    if (!selected) return;
    if(device?.opened){device.removeEventListener("inputreport",refresh);await device.close();}
    devices.clear();batteryLevels.clear();deviceKinds.clear();renderDevices();diagnostics.clear();renderDiagnostics();renderPin(0,0);
    device=selected;await device.open();device.addEventListener("inputreport",refresh);
    $("connection").textContent="Connected to "+device.productName;$("refreshBattery").disabled=false;error("");
  } catch(e){error(e.message);}
};
async function send(command) {
  if(busy || !device?.opened)return false;
  busy=true;
  try {
    const report=new Uint8Array(16);
    report.set(command);
    const current=device;let timer;try{await Promise.race([current.sendReport(1,report),new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error("The USB command timed out. Reconnect the adapter and try again.")),2500);})]);}finally{clearTimeout(timer);}
    error("");return true;
  } catch(e){error(e.message);return false;} finally {busy=false;}
}
$("copyLog").onclick=async()=>{
  try {await navigator.clipboard.writeText($("diagnostics").textContent);$("copyLog").textContent="Copied";}
  catch(e){error(e.message);}
};
$("refreshBattery").onclick=()=>send([6]);
$("start").onclick=()=>send([1]);
$("stop").onclick=()=>send([2]);
$("confirm").onclick=()=>send([3]);
navigator.hid?.addEventListener("disconnect",e=>{if(e.device===device)disconnected();});
