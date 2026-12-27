const $ = id => document.getElementById(id);
const devices = new Map();
const diagnostics = new Map();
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
function renderDevices() {
  const fragment = document.createDocumentFragment();
  for (const [slot, entry] of [...devices.entries()].sort((a,b)=>a[0]-b[0])) {
    const row = document.createElement("tr");
    for (const value of [entry.name || "Unknown device", entry.address, entry.type === 255 ? "Classic" : "BLE",
      ["Disconnected","Connecting","Connected"][entry.state] || "Unknown"]) {
      const td = document.createElement("td");
      td.textContent = value;
      row.append(td);
    }
    const action = document.createElement("td");
    const button = document.createElement("button");
    button.className = "remove";
    button.textContent = "Unpair";
    button.disabled = false;
    button.onclick = async () => {
      if (!window.confirm("Unpair " + (entry.name || entry.address) + "?")) return;
      const command = new Uint8Array(9);
      command.set([4, slot, entry.type]);
      command.set(entry.bytes, 3);
      await send(command);
    };
    action.append(button);
    if(entry.type===255){
      const mode=document.createElement("select");
      mode.setAttribute("aria-label", (entry.name||entry.address)+" Apple HID mode");
      const labels=["Auto-detect","Magic Mouse (1st generation, battery-powered)","Magic Mouse 2 / USB-C","Standard HID","Magic Trackpad (1st generation, Precision Touchpad)","Magic Trackpad 2 / USB-C (Precision Touchpad)"];
      labels.forEach((label,index)=>{
        const option=document.createElement("option");option.value=index;option.textContent=label;mode.append(option);
      });
      mode.value=entry.magicMode;
      mode.onchange=async()=>{
        const command=new Uint8Array(10);
        command.set([5,slot,entry.type]);command.set(entry.bytes,3);command[9]=Number(mode.value);
        await send(command);
      };
      action.append(mode);
      if(entry.magicModel){
        const detected=document.createElement("small");
        detected.textContent=entry.magicModel===4?"Magic Trackpad 2 / USB-C detected":entry.magicModel===3?"Magic Trackpad (1st generation) detected":entry.magicModel===1?"Magic Mouse (1st generation) detected":"Magic Mouse 2 / USB-C detected";
        action.append(detected);
      }
    }
    row.append(action);fragment.append(row);
  }
  if (!devices.size) {
    const row = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 5;
    td.textContent = "No paired devices";
    row.append(td);fragment.append(row);
  }
  $("devices").replaceChildren(fragment);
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
  $("confirm").disabled=!confirm;
}

function disconnected() {
  device?.removeEventListener("inputreport", refresh);
  device = undefined;
  devices.clear();
  $("connection").textContent = "Disconnected";
  $("status").textContent = "Connect the adapter to view its status.";$("capacity").textContent="";
  renderPin(0,0);
  $("devices").replaceChildren();
  for (const id of ["start","stop","confirm"]) $(id).disabled = true;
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
    if (slot >= MAX_REGISTERED_DEVICES) return;
    if (!data.getUint8(10)) {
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
    devices.clear();renderDevices();diagnostics.clear();renderDiagnostics();renderPin(0,0);
    device=selected;await device.open();device.addEventListener("inputreport",refresh);
    $("connection").textContent="Connected to "+device.productName;error("");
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
$("start").onclick=()=>send([1]);
$("stop").onclick=()=>send([2]);
$("confirm").onclick=()=>send([3]);
navigator.hid?.addEventListener("disconnect",e=>{if(e.device===device)disconnected();});
