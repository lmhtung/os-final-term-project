"use strict";
const $ = id => document.getElementById(id);
const text = (id, value) => { $(id).textContent = value; };
const mib = n => (n / 1048576).toFixed(2) + " MiB";
const kib = n => (n / 1024).toFixed(1) + " KiB";
const percent = (value, max) => Math.max(0, Math.min(100, 100 * value / max)) + "%";
const bar = (id, value, max) => { $(id).style.width = percent(value, max); };
const modes = ["Gốc", "Theo dõi", "Hạn mức", "Chờ", "Dự trữ", "Thích nghi", "Kế thừa ưu tiên"];
const pristine = document.querySelector(".left").cloneNode(true);
let initial, capacity, ended;

function statusMessage(message, error = false) {
  text("status", message);
  $("status").classList.toggle("error", error);
}

async function scan() {
  const current = $("port").value;
  $("start").disabled = $("scan").disabled = true;
  try {
    const {ports, preferred} = await (await fetch("/api/ports")).json();
    $("port").replaceChildren();
    for (const {device, label} of ports) {
      const option = new Option(device, device);
      option.title = label;
      $("port").add(option);
    }
    const selected = [current, preferred].find(name => ports.some(p => p.device === name));
    if (selected) $("port").value = selected;
    $("start").disabled = !ports.length;
    statusMessage(ports.length ? "Chọn cổng UART của ESP32-S3 để bắt đầu." : "Chưa có cổng UART. Cắm bo rồi quét lại.", !ports.length);
  } catch (error) {
    statusMessage("Không đọc được danh sách cổng. " + error.message, true);
  } finally {
    $("scan").disabled = false;
  }
}

function memory(sram, psram) {
  const sr = initial.sram_free - sram;
  const ps = initial.psram_free - psram;
  bar("srambar", sr, initial.sram_free);
  bar("psrambar", ps, initial.psram_free);
  text("sram", kib(sr) + " / " + kib(initial.sram_free));
  text("psram", mib(ps) + " / " + mib(initial.psram_free));
}

function update({event, values: v, line, message}) {
  if (event === "error") throw new Error(message);
  const log = $("log");
  const follow = log.scrollHeight - log.scrollTop - log.clientHeight < 40;
  log.append(document.createTextNode(line + "\n"));
  if (follow) log.scrollTop = log.scrollHeight;
  $("save").disabled = false;
  switch (event) {
    case "BOOT":
      capacity = +v.psram;
      text("mode", v.mode + " · " + modes[Number(v.mode.slice(1))]);
      statusMessage("Đang kiểm tra kernel " + v.kernel + " · TCB " + v.tcb + " byte · " + mib(capacity) + " PSRAM");
      if (v.mode === "M0" || v.mode === "M1") text("limit", "Không đặt hạn mức PSRAM.");
      break;
    case "INVENTORY":
      initial = v;
      statusMessage("Đang chạy trên hai lõi · " + v.frames + " khung ảnh");
      memory(v.sram_free, v.psram_free);
      break;
    case "BURST":
      text("burst", v.queues + " queue tải · " + v.denials + " yêu cầu bị từ chối");
      memory(v.sram_free, initial.psram_free);
      break;
    case "FRAME":
      memory(v.sram_free, v.psram_free);
      if (v.limit && +v.limit <= capacity) {
        $("marker").hidden = false;
        $("marker").style.left = percent(v.limit, initial.psram_free);
        text("limit", "Hạn mức A " + mib(v.limit) + " · Đang giữ " + mib(v.used));
        text("waits", v.waits + " lần chờ");
      }
      text("producer", v.producer === "MEMWAIT_QUOTA" ? "A đang chờ bộ nhớ" : "A không chờ hạn mức");
      text("speed", (+v.elapsed_ms / 1000).toFixed(2) + " giây đã trôi qua");
      break;
    case "ACCOUNT":
      $("marker").hidden = true;
      text("limit", "Đỉnh A " + mib(v.psram_peak) + (+v.limit_final <= capacity ?
        " · Hạn mức cuối " + mib(v.limit_final) + " · Tăng " + v.grow + ", giảm " + v.shrink : " · Không đặt hạn mức"));
      text("waits", v.waits + " lần chờ · " + v.timeouts + " hết hạn");
      break;
    case "IMAGE":
      memory(v.sram_low, v.psram_low);
      text("producer", "Đã xử lý xong hàng đợi");
      text("speed", v.fps + " khung/s · " + (v.elapsed_us / 1e6).toFixed(2) + " giây");
      text("image", "Bỏ " + v.dropped + " khung · Mã kiểm " + v.checksum);
      break;
    case "TEMP":
      text("sensor", "Chậm nhất " + v.worst_ticks + " tick · " + v.pool_hits + " gói từ pool");
      break;
    case "END":
      ended = true;
      statusMessage(line === "END,PASS" ? "Đã hoàn thành kiểm tra. Xem số khung bị bỏ và mẫu đúng hạn bên dưới." : "Kiểm tra thất bại. Xem nhật ký UART.", line !== "END,PASS");
      break;
  }
  if (event === "FRAME" || event === "IMAGE") {
    text("frames", v.processed + " / " + initial.frames);
    bar("progress", v.processed, initial.frames);
  }
  if (event === "FRAME" || event === "TEMP") {
    text("temp", (v.temp ?? v.last_c) + " °C");
    text("samples", v.on_time + " / " + v.samples + " mẫu đúng hạn");
    bar("ontime", v.on_time, Math.max(1, +v.samples));
  }
}

async function measure() {
  $("start").disabled = $("scan").disabled = $("port").disabled = $("save").disabled = true;
  document.querySelector(".left").replaceWith(pristine.cloneNode(true));
  text("log", "");
  ended = false;
  statusMessage("Đang khởi động lại bo qua " + $("port").value + "…");
  try {
    const response = await fetch("/api/run?port=" + encodeURIComponent($("port").value), {
      method: "POST", headers: {"X-Heap-Lab": "run"}
    });
    if (!response.ok) throw new Error(response.status === 409 ? "Một lượt đo đang chạy." : "Kiểm tra cổng USB-UART và quét lại.");
    const reader = response.body.pipeThrough(new TextDecoderStream()).getReader();
    let pending = "";
    for (;;) {
      const {value, done} = await reader.read();
      if (done) break;
      const lines = (pending + value).split("\n");
      pending = lines.pop();
      for (const line of lines) if (line) update(JSON.parse(line));
    }
    if (!ended) throw new Error("Luồng UART dừng trước khi có kết quả.");
  } catch (error) {
    statusMessage(error.message, true);
  } finally {
    $("start").disabled = $("scan").disabled = $("port").disabled = false;
  }
}

$("save").onclick = () => {
  const link = document.createElement("a");
  link.href = URL.createObjectURL(new Blob([$("log").textContent], {type:"text/plain"}));
  link.download = "kernel-" + Date.now() + ".txt";
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
};
$("start").onclick = measure;
$("scan").onclick = scan;
scan();
