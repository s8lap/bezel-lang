//! case: s28_9_5302
//! doc: spec
//! section: 28.9
//! title: strings added to an Array<Object> through `as Object` stay valid and print their lengths
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.1
//! expect: run
//! output: 690
//! issue: 10220
//! notes: Each stored element is `p{i}` (1+L characters): 200 + 490 = 690.
module M;
class Program
  public static method Put(x: string, l: Array<Object>): int
    l.Add(x as Object);
    return 0;
  end Put;
  public static method Main(): int
    var acc := 0;
    var arr := new Array<Object>();
    for var i in 0..<200 do
      var p := "p" + i.ToString();
      acc := acc + Put(p, arr);
    end for;
    for var e in arr do acc := acc + e.ToString().Length; end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
