// CPace (cpace.ts) against the test vectors of draft-irtf-cfrg-cpace-21, appendix A.1 and B.3 (ristretto255, SHA-512).
// The firmware's host test (firmware/openhomehub/pair_host) checks cpace.h against the same numbers.
import { describe, expect, it } from "vitest";
import { generator, generatorString, isk, lvCat, macKey, prependLen, sampleScalar, scalarFromBytes, scalarMultVfy, share } from "../src/cpace.ts";

const hex = (s: string) => Buffer.from(s.replace(/\s+/g, ""), "hex");
const PRS = Buffer.from("Password"), CI = hex("0b415f696e69746961746f720b425f726573706f6e646572"), sid = hex("7e4b4791d6a8ef019b936c79fb7f2c57");
const ya = hex("da3d23700a9e5699258aef94dc060dfda5ebb61f02a5ea77fad53f4ff0976d08");
const yb = hex("d2316b454718c35362d83d69df6320f38578ed5984651435e2949762d900b80d");

describe("cpace", () => {
  it("prepend_len and lv_cat (A.1)", () => {
    expect(prependLen(Buffer.alloc(0)).toString("hex")).toBe("00");
    expect(prependLen(Buffer.from("1234")).toString("hex")).toBe("0431323334");
    expect(prependLen(Buffer.from([...Array(127).keys()])).subarray(0, 1).toString("hex")).toBe("7f");
    expect(prependLen(Buffer.from([...Array(128).keys()])).subarray(0, 3).toString("hex")).toBe("800100");
    expect(lvCat(Buffer.from("1234"), Buffer.from("5"), Buffer.alloc(0), Buffer.from("678")).toString("hex")).toBe("043132333401350003363738");
  });

  it("the generator, the shares, K and ISK of the draft's ristretto255 vectors (B.3)", () => {
    expect(generatorString(PRS, CI, sid).toString("hex")).toBe(
      "11435061636552697374726574746f3235350850617373776f726464" + "00".repeat(100) +
      "180b415f696e69746961746f720b425f726573706f6e646572107e4b4791d6a8ef019b936c79fb7f2c57");
    const g = generator(PRS, CI, sid);
    expect(Buffer.from(g.toBytes()).toString("hex")).toBe("222b6b195fe84b1652badb6f6a3ae3d24341e7306967f0b8115b40d5698c7e56");
    const Ya = share(scalarFromBytes(ya), g), Yb = share(scalarFromBytes(yb), g);
    expect(Buffer.from(Ya).toString("hex")).toBe("d6bac480f2c386c394efc7c47adb9925dcd2630b64f240c50f8d0eec482b9157");
    expect(Buffer.from(Yb).toString("hex")).toBe("3ea7e0b19560d7c0b0f5734f63b955286dfa8232b5ebe63324e2d9e7433f7258");
    const Ka = scalarMultVfy(scalarFromBytes(ya), Yb)!, Kb = scalarMultVfy(scalarFromBytes(yb), Ya)!;
    expect(Buffer.from(Ka).toString("hex")).toBe("80b69a8a76457ab6a4d7f887a4bf6b55a2f80ac19c333f917a05fc9887c8b40f");
    expect(Buffer.from(Kb)).toEqual(Buffer.from(Ka));
    expect(isk(sid, Ka, Ya, Buffer.from("ADa"), Yb, Buffer.from("ADb")).toString("hex")).toBe(
      "b69effbf61b51d56401c0f65601abe428de8206feaaf0e32198896dcae7b35cd2b38950a39dfd5d4a79164614c2984f7daa460b588c1e80c3fa2068af7900447");
  });

  it("refuses the identity and encodings that are not points", () => {
    const y = sampleScalar();
    expect(scalarMultVfy(y, Buffer.alloc(32))).toBeNull();                     // the identity's encoding
    expect(scalarMultVfy(y, Buffer.alloc(32, 0xff))).toBeNull();               // not canonical
    expect(scalarMultVfy(y, Buffer.alloc(31))).toBeNull();
  });

  it("another password gives another generator and another key", () => {
    const g1 = generator(Buffer.from("123456"), CI, sid), g2 = generator(Buffer.from("123457"), CI, sid);
    expect(g1.equals(g2)).toBe(false);
    const a = sampleScalar(), b = sampleScalar();
    const Ya = share(a, g1), Yb = share(b, g2);
    const k1 = isk(sid, scalarMultVfy(a, Yb)!, Ya, Buffer.alloc(0), Yb, Buffer.alloc(0));
    const k2 = isk(sid, scalarMultVfy(b, Ya)!, Ya, Buffer.alloc(0), Yb, Buffer.alloc(0));
    expect(k1.equals(k2)).toBe(false);
    expect(macKey(sid, k1).length).toBe(64);
  });

  it("samples scalars below 2^252", () => {
    for (let i = 0; i < 50; i++) { const y = sampleScalar(); expect(y > 0n && y < 1n << 252n).toBe(true); }
  });
});
