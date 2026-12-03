//! case: s28_9_5301
//! doc: spec
//! section: 28.9
//! title: strings stored into an Array<Object> by index-set twice and read back stay valid
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.1
//! expect: run
//! output: 1384
//! issue: 10220
//! notes: A string is a runtime-managed type (§28.9), so storing it in a slot never
//!   transfers a disposal obligation. acc = sum over i of (len p + len p) =
//!   2*(200+490) = 1380; the final arr[0] is `p199` (4 characters): 1384.
module M;
class Program
  public static method Put(x: string, l: Array<Object>): int
    l[0] := x;
    l[0] := x;
    return x.Length;
  end Put;
  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    arr.Add("seed");
    for var i in 0..<200 do
      var p := "p" + i.ToString();
      acc := acc + Put(p, arr) + p.Length;
    end for;
    Console.WriteLine(acc + arr[0].ToString().Length);
    return 0;
  end Main;
end Program;
