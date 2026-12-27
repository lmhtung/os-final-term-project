"use strict";
const $ = id => document.getElementById(id);
const put = (id, value) => { $(id).textContent = value; };
const fmt = (n, digits = 0) => Number(n).toLocaleString("vi-VN", {
  maximumFractionDigits: digits, minimumFractionDigits: digits
});
const secs = ms => fmt(ms / 1000, 2) + " s";
const mib = bytes => fmt(bytes / 1048576, 1) + " MiB";
const profiles = {
  M0: ["Cấp phát mặc định", "Nếu xin bộ nhớ thất bại, ứng dụng bỏ ảnh và thử ảnh tiếp theo."],
  M1: ["Theo dõi bộ nhớ", "Ghi nhận nhóm giữ bộ nhớ, chưa giới hạn dung lượng."],
  M2: ["Hạn mức cố định", "Khi vượt hạn mức, A bị từ chối ngay và bỏ ảnh."],
  M3: ["Chờ bộ nhớ", "A có thể chờ bộ lọc xử lý xong và trả bộ nhớ."],
  M4: ["Dự trữ cho B", "A có thể chờ. B có vùng riêng cho bản tin nhiệt độ."],
  M5: ["Cấp phát thích nghi", "A có thể chờ. Hệ thống tự điều chỉnh hạn mức và dành RAM cho B."],
  M6: ["Kế thừa ưu tiên", "Mở rộng M5 bằng cách nâng tạm ưu tiên để bộ nhớ được trả sớm hơn."]
};

// Replay only reported snapshots. The UART does not identify individual dropped frames.
function parse(line) {
  const [kind, ...parts] = line.split(",");
  const v = Object.fromEntries(parts.filter(p => p.includes("=")).map(p => p.split("=", 2)));
  return {kind, v, line};
}

function readRun(lines, verified) {
  const run = {lines, verified, points: [], end: Infinity};
  for (const {kind, v} of lines.map(parse)) {
    if (kind === "FRAME") run.points.push(v);
    if (kind === "HOARD" && v.by === "SYSTEM" && v.b === "dynamic") run.trial = v;
    run[kind] = v;
  }
  run.mode = run.BOOT?.mode;
  run.n = Number(run.INVENTORY?.frames || 0);
  if (verified) run.end = run.IMAGE.elapsed_us / 1000;
  return run;
}

function snapshot(run, ms) {
  const points = run.points.filter(p => +p.elapsed_ms <= ms);
  const frame = points.at(-1);
  const done = run.verified && ms >= run.end;
  const image = done ? run.IMAGE : frame;
  const sensor = done ? run.TEMP : frame;
  const ratio = +sensor?.samples ? 100 * sensor.on_time / sensor.samples : null;
  return {run, points, frame, done, image, sensor, ratio, processed: +(image?.processed || 0),
    elapsed: done ? run.end : +(frame?.elapsed_ms || 0)};
}

let samples, paired = [], selection = 0, playing = false, timer, duration, busy = false;
const defaultIntro = $("intro").textContent;

function showMessage(msg = "") {
  $("notice").hidden = !msg;
  put("notice", msg);
}

function selectLog(index) {
  selection = index;
  [...$("logTabs").children].forEach((button, i) => button.setAttribute("aria-pressed", i === index));
  const run = paired[index];
  put("log", run?.lines.join("\n") || "Chờ dữ liệu UART…");
  $("save").disabled = !run?.lines.length;
  $("log").scrollTop = $("log").scrollHeight;
}

function prepareLayout(runs, live) {
  paired = runs;
  $("dashboard").hidden = false;
  $("cards").replaceChildren();
  $("logTabs").replaceChildren();
  for (const [i, run] of runs.entries()) {
    const card = $("card").content.firstElementChild.cloneNode(true);
    const [name, how] = profiles[run.mode] || ["Khởi động", "Chờ bo gửi cấu hình…"];
    card.classList.toggle("baseline", run.mode === "M0");
    card.querySelector(".mode").textContent = run.mode || "…";
    card.querySelector(".name").textContent = name;
    card.querySelector(".how").textContent = how;
    card.querySelector(".cells").replaceChildren(...Array.from({length:run.n}, () => document.createElement("i")));
    $("cards").append(card);
    const button = document.createElement("button");
    button.textContent = (run.mode || "UART") + (live && i === runs.length - 1 ? " · Trên bo" : " · Đã lưu");
    button.onclick = () => selectLog(i);
    $("logTabs").append(button);
  }
  selectLog(runs.length - 1);
}

function showCard(s, index, live) {
  const {run, done, sensor, image, processed, elapsed, ratio} = s;
  const card = $("cards").children[index];
  const field = name => card.querySelector("." + name);
  const text = (name, value) => { field(name).textContent = value; };
  const origin = live ? (index === paired.length - 1 ? "Bo" : "Mẫu") + " · " : "";
  text("state", origin + (done ? "Đã xong" : busy ? "Đang đo" : playing ? "Đang phát" : "Tạm dừng"));
  text("count", processed);
  text("total", run.n ? `/ ${run.n} ảnh` : "ảnh");
  text("drops", done ? `Bỏ ${image.dropped} ảnh` : "Đang đếm ảnh");
  field("drops").classList.toggle("warn", done && +image.dropped > 0);
  field("drops").classList.toggle("good", done && +image.dropped === 0);
  for (const [i, cell] of Array.from(field("cells").children).entries()) {
    cell.className = i < processed ? "done" : done ? "lost" : "";
  }
  text("duration", (done ? "Kết thúc sau " : "Mốc đo ") + secs(elapsed));
  text("fps", done ? fmt(image.fps, 2) + " ảnh/s" : "Chờ kết quả cuối");
  const temp = sensor?.last_c ?? sensor?.temp;
  text("temp", temp == null ? "" : fmt(temp,1) + " °C");
  text("rate", ratio == null ? "Chưa có mẫu" : fmt(ratio, ratio === 100 ? 0 : 2) + "% đúng hạn");
  field("rate").classList.toggle("warn", ratio != null && ratio < 99);
  text("samples", sensor ? `${fmt(sensor.on_time)}/${fmt(sensor.samples)} bản tin trong 10 ms` : "B đo mỗi 10 ms");
  text("late", sensor ? fmt(sensor.samples - sensor.on_time) + " trễ hoặc thiếu" : "");
}

function explain(s, other, live) {
  const {run, frame, processed, done, image, ratio} = s;
  const success = done && +image.dropped === 0 && ratio >= 99;
  document.querySelector(".verdict").classList.toggle("caution", done && !success);
  let head, detail;
  if (!done) {
    head = "A tạo ảnh nhanh hơn tốc độ lọc biên";
    detail = "Mỗi ảnh chiếm 512 KiB trong PSRAM. Lọc xong một ảnh, A trả khối nhớ để ảnh kế tiếp có thể dùng lại.";
    if (run.n === 144) {
      head = "Bên nhận ảnh sẽ chậm lại ở khung 24–35";
      detail = "Cứ 200 ms có một yêu cầu mới. Trong đợt nghẽn, bên nhận mất thêm 600 ms mỗi ảnh. Theo dõi số ảnh được xử lý và hạn mức của A.";
    } else if (frame?.producer === "MEMWAIT_QUOTA") {
      head = `${run.mode} · A đang chờ bộ nhớ, B vẫn đo nhiệt độ`;
      detail = `A đã chạm hạn mức ${mib(frame.limit)}. Mỗi khi lọc xong một ảnh, A trả 512 KiB để nhận ảnh tiếp theo. B đã chuyển đúng hạn ${fmt(frame.on_time)}/${fmt(frame.samples)} bản tin.`;
    } else if (+frame?.waits && +frame.used < +frame.limit) {
      head = "A đang xử lý nốt các ảnh còn trong hàng đợi";
      detail = `A còn giữ ${mib(frame.used)} trong hạn mức ${mib(frame.limit)}. Hạn mức và dung lượng đang dùng có thể khác nhau.`;
    }
    if (other?.done) detail += ` M0 đã dừng và bỏ ${other.image.dropped} ảnh.`;
  } else {
    const diff = other?.done ? processed - other.processed : 0;
    head = diff > 0 ? `${run.mode} xử lý thêm ${diff} ảnh so với M0` : `${run.mode} xử lý ${processed}/${run.n} ảnh`;
    if (ratio < 99) head += " · B chưa đạt 99% đúng hạn";
    else if (success) head += " · B đạt mục tiêu đúng hạn";
    else head += ` · Bỏ ${image.dropped} ảnh`;
    if (diff > 0) {
      detail = `M0 kết thúc sau ${secs(other.elapsed)} vì bỏ ${other.image.dropped} ảnh. ${run.mode} chạy ${secs(s.elapsed)} để xử lý ${processed} ảnh. `;
      detail += other.ratio === 100 && ratio === 100 ? "Cả hai đều chuyển 100% bản tin đúng hạn." : "So tỷ lệ đúng hạn của B ở hai lượt.";
      if (live) detail += " M0 là mốc đã lưu từ bài mở rộng.";
    } else {
      detail = `Mục tiêu là xử lý đủ ${run.n} ảnh và chuyển ít nhất 99% bản tin trong 10 ms. `;
      if (run.W2) detail += +run.W2.recovery_ticks < 0 ? "Độ trễ ảnh chưa phục hồi khi kết thúc." : "Độ trễ ảnh phục hồi sau " + secs(+run.W2.recovery_ticks) + ".";
      else detail += "Thời gian ngắn hơn có thể do bỏ ảnh.";
    }
  }
  if ($("headline").textContent !== head) put("headline",head);
  if ($("reason").textContent !== detail) put("reason",detail);
}

// The curve joins measured samples. The final limit is reported separately after cleanup.
function plot(s) {
  const {run,points,frame,done} = s;
  const inv = run.INVENTORY;
  $("ramPanel").hidden = !inv;
  if (!inv) return;
  const bounded = Number(run.mode.slice(1)) >= 2;
  const adaptive = ["M5","M6"].includes(run.mode);
  const account = done ? run.ACCOUNT : null;
  put("ramMode",run.mode);
  put("ramTitle", adaptive ? "Hạn mức bộ nhớ thay đổi thế nào?" : "Bộ nhớ ảnh thay đổi thế nào?");
  put("ramInfo", adaptive
    ? "A bắt đầu với 2 MiB, đủ cho 4 ảnh. Khi tải tăng, hệ thống cho phép A giữ tối đa 7,5 MiB, đủ cho 15 ảnh."
    : "Mỗi ảnh dùng 512 KiB trong PSRAM. Sau khi lọc biên, khối nhớ được trả lại.");
  const size = +run.BOOT.psram;
  const span = Math.max(run.n === 144 ? 30000 : 13000, s.elapsed);
  const x = p => 36 + 582 * p.elapsed_ms / span;
  const y = bytes => 145 - 130 * bytes / size;
  const used = p => p.used != null ? +p.used : Math.max(0, inv.psram_free - p.psram_free);
  const line = fn => points.map(p => `${x(p)},${y(fn(p))}`).join(" ");
  const grid = [0,2,4,6,8].map(n => `<line class="grid" x1="36" x2="618" y1="${y(n*1048576)}" y2="${y(n*1048576)}"/><text x="22" y="${y(n*1048576)+4}" text-anchor="end">${n}</text>`).join("");
  const ticks = [0,1,2,3,4].map(i => `<text x="${36+582*i/4}" y="167" text-anchor="middle">${fmt(span*i/4000, i%4 ? 2 : 0)} s</text>`).join("");
  // Only numeric coordinates and locally formatted axis labels enter the SVG.
  $("chart").innerHTML = `<svg viewBox="0 0 646 178" role="img" aria-label="PSRAM theo thời gian, trục dọc từ 0 đến 8 MiB">
    <defs><linearGradient id="shade" x2="0" y2="1"><stop stop-color="#60e2bf" stop-opacity=".28"/><stop offset="1" stop-color="#60e2bf" stop-opacity=".02"/></linearGradient></defs>
    ${grid}${ticks}
    ${frame ? `<polygon fill="url(#shade)" points="${x(points[0])},145 ${line(used)} ${x(frame)},145"/>
      <polyline class="trace" points="${line(used)}"/>
      ${bounded ? `<polyline class="ceiling" points="${line(p=>p.limit)}"/>` : ""}
      ${points.map(p=>`<circle cx="${x(p)}" cy="${y(used(p))}" r="3.5" fill="#60e2bf"><title>${secs(p.elapsed_ms)} · ${mib(used(p))}</title></circle>`).join("")}` : ""}
    </svg>`;
  $("limitKey").hidden = !bounded;
  put("usedKey",run.mode === "M0" ? "Mức giảm PSRAM trống (MiB)" : "A đang giữ (MiB)");
  let summary = "Chờ ảnh đầu tiên. Các điểm trên đồ thị là mẫu bo gửi sau ảnh đầu và mỗi 8 ảnh.";
  if (frame) summary = `Ở mốc ${secs(frame.elapsed_ms)}, ${run.mode === "M0" ? "PSRAM trống giảm" : "A giữ"} ${mib(used(frame))}` +
    (bounded ? " trên hạn mức " + mib(frame.limit) : "") + ".";
  if (account && bounded) {
    summary = `Đỉnh sử dụng ${mib(account.psram_peak)}. Sau khi dọn bộ nhớ, hạn mức là ${mib(account.limit_final)}. ` +
      (adaptive ? `Tăng ${account.grow} lần, giảm ${account.shrink} lần. ` : "") +
      (+account.live || +account.pending ? "Còn cấp phát chưa thu hồi." : "A đã trả hết bộ nhớ.");
  }
  put("ramSummary",summary);
  put("sram", "SRAM trống khi tạo hàng đợi · " + fmt((run.BURST || inv).sram_free/1024,1) + " KiB");
  put("waits",bounded ? `Chờ ${account?.waits ?? frame?.waits ?? 0} lần` +
    (account ? ` · Hết hạn ${account.timeouts} lần` : "") : "Không đặt hạn mức");
}

function showTrial(states) {
  const visible = states.every(({done,run}) => done && run.trial);
  $("hoard").hidden = !visible;
  if (!visible) return;
  const rows = states.map(({run}) => {
    const row = document.createElement("div");
    row.className = "trial";
    const blocks = document.createElement("div");
    blocks.className = "cells";
    const errors = Number(run.trial.b_failed), total = Number(run.trial.b_samples);
    for (let i=0; i<total; i++) {
      const cell = document.createElement("i");
      cell.className = i < errors ? "lost" : "done";
      blocks.append(cell);
    }
    const count = document.createElement("b");
    count.textContent = `${errors}/${total} lần lỗi`;
    count.className = errors ? "warn" : "good";
    row.append(run.mode,blocks,count);
    return row;
  });
  $("proof").replaceChildren(...rows);
  put("prose", states.length === 2
    ? "M5 có vùng dự trữ cho B. Đây là bài kiểm tra cấp phát độc lập với tỷ lệ bản tin đúng hạn trong lúc xử lý ảnh."
    : "Mỗi ô là một lần xin bộ nhớ. Ô gạch chéo biểu thị một lần thất bại.");
}

function render(ms, live = false) {
  const states = paired.map((run,i) => snapshot(run, live && i === 0 && paired.length > 1 ? Infinity : ms));
  states.forEach((s,i)=>showCard(s,i,live));
  const focus = states.at(-1);
  explain(focus, states.length > 1 ? states[0] : null, live);
  plot(focus);
  showTrial(states);
}

function pause() {
  playing = false;
  cancelAnimationFrame(timer);
  put("play", +$("seek").value >= duration ? "▶  Phát lại" : "▶  Tiếp tục");
}

function seek(ms) {
  const value = Math.min(duration,Math.round(ms));
  $("seek").value = value;
  put("clock",secs(value) + " / " + secs(duration));
  if (value >= duration) pause();
  render(value);
}

function play() {
  if (playing) { pause(); seek(+$("seek").value); return; }
  const start = performance.now() - (+$("seek").value >= duration ? 0 : +$("seek").value);
  playing = true;
  put("play","Ⅱ  Tạm dừng");
  let previous = -Infinity;
  function tick(now) {
    if (now - previous > 80 || now - start >= duration) {
      previous = now;
      seek(now - start);
    }
    if (playing) timer = requestAnimationFrame(tick);
  }
  timer = requestAnimationFrame(tick);
}

function showExamples() {
  if (!samples || busy) return;
  showMessage();
  $("player").hidden = false;
  $("live").hidden = $("back").hidden = true;
  put("intro",defaultIntro);
  put("source","Bản ghi trên bo · Hai lượt riêng, cùng mốc bắt đầu");
  put("foot","Hai lượt mở rộng M0 và M5 trên ESP32-S3 được phát lại theo thời gian xử lý ảnh. Nhật ký lưu toàn bộ lượt. Đo trên bo sẽ khởi động lại qua UART, hãy đóng IDF Monitor trước.");
  prepareLayout(samples,false);
  duration = Math.ceil(Math.max(...samples.map(run=>run.end)));
  $("seek").max = duration;
  $("seek").disabled = $("play").disabled = false;
  seek(duration);
}

async function loadExamples() {
  try {
    const response = await fetch("/api/examples");
    if (!response.ok) throw new Error();
    const data = await response.json();
    samples = [readRun(data.M0,true), readRun(data.M5,true)];
    showExamples();
  } catch {
    put("source","Chưa có cặp bản ghi M0 và M5 hợp lệ");
    $("player").hidden = true;
    showMessage("Có thể đo trực tiếp trên bo. Cần đủ hai log mẫu trong results để phát lại.");
  }
}

async function scan() {
  const current = $("port").value;
  $("scan").disabled = $("start").disabled = true;
  try {
    const {ports,preferred} = await (await fetch("/api/ports")).json();
    $("port").replaceChildren();
    for (const {device,label} of ports) {
      const option = new Option(device,device);
      option.title = label;
      $("port").add(option);
    }
    const selected = [current,preferred].find(name => ports.some(p=>p.device===name));
    if (selected) $("port").value = selected;
    if (!ports.length) $("port").add(new Option("Chưa có cổng",""));
    $("start").disabled = !ports.length || busy;
  } catch {
    showMessage("Không đọc được danh sách cổng. Hãy kiểm tra máy chủ rồi quét lại.");
  } finally {
    $("scan").disabled = busy;
  }
}

function updateLive(lines, verified) {
  const run = readRun(lines,verified);
  const compare = samples && run.mode !== "M0" && run.n === 96 &&
    +run.INVENTORY.period_ms === 0 && +run.INVENTORY.frame_bytes === 524288;
  const runs = compare ? [samples[0],run] : [run];
  if (paired.length !== runs.length || paired.at(-1)?.n !== run.n || paired.at(-1)?.mode !== run.mode) {
    prepareLayout(runs,true);
  } else {
    paired = runs;
    if (selection === runs.length - 1) {
      const log = $("log");
      const follow = log.scrollHeight - log.scrollTop - log.clientHeight < 44;
      put("log",lines.join("\n"));
      if (follow) log.scrollTop = log.scrollHeight;
    }
  }
  put("source", (compare ? "M0 đã lưu · " : "") + (run.mode || "UART") + " trên " + $("port").value);
  put("live", verified ? "Đã xác minh log · Đo xong" : run.n ? "Đang xử lý ảnh…" : "Đang kiểm tra kernel…");
  if (run.n) {
    put("intro", run.n === 144 ? "Bo tạo 144 ảnh, cứ 200 ms một ảnh. Bên nhận chậm thêm 600 ms ở khung 24–35. B vẫn phải gửi bản tin trong 10 ms."
      : defaultIntro.replaceAll("96",run.n));
    render(Infinity,true);
  } else {
    $("ramPanel").hidden = $("hoard").hidden = true;
    showCard(snapshot(run,0),0,true);
    put("headline","Bo đang kiểm tra kernel trước khi tạo ảnh");
    put("reason","Theo dõi nhật ký UART. Bộ đếm ảnh bắt đầu khi bo báo dung lượng bộ nhớ ban đầu.");
  }
}

async function measure() {
  if (busy) return;
  pause();
  showMessage();
  busy = true;
  paired = [];
  $("start").disabled = $("scan").disabled = $("port").disabled = true;
  $("back").hidden = $("player").hidden = $("dashboard").hidden = true;
  $("live").hidden = false;
  document.body.classList.add("measuring");
  put("source","Đo trực tiếp · " + $("port").value);
  put("intro","Bo sẽ chạy cấu hình đã nạp. Mỗi lượt chỉ đo một cấu hình.");
  put("live","Đang khởi động lại bo…");
  put("foot","Đọc dữ liệu UART trực tiếp. Chỉ đối chiếu với mốc M0 đã lưu khi bo chạy tải dồn 96 ảnh. Mốc M0 có các bài kiểm tra mở rộng trước tải ảnh.");
  const lines = [];
  let verified = false;
  try {
    const response = await fetch("/api/run?port=" + encodeURIComponent($("port").value), {
      method: "POST", headers: {"X-Heap-Lab":"run"}
    });
    if (!response.ok) throw new Error(response.status === 409 ? "Một lượt đo đang chạy." : "Kiểm tra cổng USB–UART và quét lại.");
    const reader = response.body.pipeThrough(new TextDecoderStream()).getReader();
    let pending = "";
    for (;;) {
      const {value,done} = await reader.read();
      if (done) break;
      const records = (pending + value).split("\n");
      pending = records.pop();
      for (const record of records) {
        if (!record) continue;
        const event = JSON.parse(record);
        if (event.event === "error") throw new Error(event.message);
        if (event.event === "verified") verified = true;
        else lines.push(event.line);
        updateLive(lines,verified);
      }
    }
    if (!verified) throw new Error("Luồng dữ liệu dừng trước khi xác minh được kết quả.");
  } catch (err) {
    showMessage(err.message);
    put("live","Đo chưa hoàn tất");
    if (paired.length) {
      put("headline","Chưa đủ dữ liệu để kết luận");
      put("reason","Kiểm tra nhật ký và thử lại sau khi đóng IDF Monitor.");
      $("cards").lastElementChild.querySelector(".state").textContent = "Gián đoạn";
      document.querySelector(".verdict").classList.add("caution");
    }
  } finally {
    busy = false;
    document.body.classList.remove("measuring");
    $("start").disabled = $("scan").disabled = $("port").disabled = false;
    $("back").hidden = !samples;
  }
}

$("save").onclick = () => {
  const link = document.createElement("a");
  link.href = URL.createObjectURL(new Blob([$("log").textContent + "\n"], {type:"text/plain"}));
  link.download = "kernel-" + paired[selection].mode + "-" + Date.now() + ".txt";
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href),1000);
};
$("seek").oninput = () => { pause(); seek(+$("seek").value); };
$("play").onclick = play;
$("back").onclick = showExamples;
$("start").onclick = measure;
$("scan").onclick = scan;
$("start").title = "Đóng IDF Monitor. Bo sẽ khởi động lại bằng cấu hình đã nạp.";
loadExamples().then(scan);
