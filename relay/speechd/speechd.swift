// openhomehub-speechd: a persistent macOS speech helper for the relay (src/tts.ts). It keeps AVSpeechSynthesizer and the
// voices loaded, so a sentence costs 30 to 300 ms instead of the second `say` needs to start and load its voice.
// Built by the relay itself with swiftc (Xcode Command Line Tools) into <data dir>/bin, or by scripts/install.sh.
//
// stdin: one JSON job per line, {"id":1,"text":"...","voice":"Anna","rate":0}   (rate: words per minute, 0 = the voice's own)
// stdout: binary frames, little-endian: uint32 id, int32 n, then n bytes of PCM16 LE mono 24 kHz.
//         n = 0 ends a job; n = -1 means the job failed (unknown voice). Jobs run one at a time, in order.
// Nothing is written to disk and nothing is logged.
import AVFoundation
import Foundation

let OUT_RATE = 24000.0
let outFormat = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: OUT_RATE, channels: 1, interleaved: true)!
let synth = AVSpeechSynthesizer()
let out = FileHandle.standardOutput
let outLock = NSLock()

func frame(_ id: UInt32, _ n: Int32, _ data: Data = Data()) {
  var h = Data(count: 8)
  h.withUnsafeMutableBytes { p in
    p.storeBytes(of: id.littleEndian, toByteOffset: 0, as: UInt32.self)
    p.storeBytes(of: n.littleEndian, toByteOffset: 4, as: Int32.self)
  }
  outLock.lock(); out.write(h + data); outLock.unlock()
}

// The voice `say -v <name>` would use: the same name, the best quality installed (compact over super-compact).
var voiceCache: [String: AVSpeechSynthesisVoice] = [:]
func voice(_ name: String) -> AVSpeechSynthesisVoice? {
  if let v = voiceCache[name] { return v }
  let all = AVSpeechSynthesisVoice.speechVoices().filter { $0.name == name || $0.identifier == name }
  let v = all.sorted { a, b in
    a.quality.rawValue != b.quality.rawValue ? a.quality.rawValue > b.quality.rawValue : !a.identifier.contains("super-compact")
  }.first
  if let v = v { voiceCache[name] = v }
  return v
}

struct Job: Decodable { let id: UInt32; let text: String; let voice: String; let rate: Double }
var queue: [Job] = []
var busy = false
let jobs = DispatchQueue(label: "jobs")

// `say -r` is words per minute; AVSpeechUtterance.rate is 0...1 with 0.5 the voice's normal speed (about 185 wpm).
func avRate(_ wpm: Double) -> Float { Float(min(0.75, max(0.2, 0.5 * wpm / 185.0))) }

func run(_ job: Job) {
  guard let v = voice(job.voice) else { frame(job.id, -1); done(); return }
  let u = AVSpeechUtterance(string: job.text)
  u.voice = v
  if job.rate > 0 { u.rate = avRate(job.rate) }
  var conv: AVAudioConverter? = nil
  var finished = false
  synth.write(u) { buf in
    if finished { return }
    guard let pcm = buf as? AVAudioPCMBuffer else { return }
    if pcm.frameLength == 0 { finished = true; frame(job.id, 0); done(); return }   // the end of this utterance
    if conv == nil || conv!.inputFormat != pcm.format { conv = AVAudioConverter(from: pcm.format, to: outFormat) }
    let cap = AVAudioFrameCount(Double(pcm.frameLength) * OUT_RATE / pcm.format.sampleRate) + 64
    guard let o = AVAudioPCMBuffer(pcmFormat: outFormat, frameCapacity: cap) else { return }
    var fed = false
    var err: NSError?
    conv!.convert(to: o, error: &err) { _, status in
      if fed { status.pointee = .noDataNow; return nil }
      fed = true; status.pointee = .haveData; return pcm
    }
    let n = Int(o.frameLength) * 2
    if n > 0 { frame(job.id, Int32(n), Data(bytes: o.int16ChannelData![0], count: n)) }
  }
}
func done() { jobs.async { busy = false; next() } }
func next() {
  if busy || queue.isEmpty { return }
  busy = true
  let j = queue.removeFirst()
  DispatchQueue.main.async { run(j) }
}

DispatchQueue.global().async {
  while let line = readLine() {
    guard let d = line.data(using: .utf8), let j = try? JSONDecoder().decode(Job.self, from: d) else { continue }
    jobs.async { queue.append(j); next() }
  }
  exit(0)   // the relay closed stdin
}
RunLoop.main.run()
