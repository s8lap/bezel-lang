//! case: s28_9_6001
//! doc: spec
//! section: 28.9
//! title: closures a by-value record member returns capture this by copy and outlive the record
//! rule: a copyable value receiver's `this` is captured by copy
//! cites: 28.9, 28.3, 9.4
//! expect: run
//! stdout: 21280
//! notes: Harvested from the #10515 review (rev-m179, probe q11_member_lambda_kept; unvetted file rewritten). Per
//!   §28.9 a copyable value receiver's this is captured by copy, so the closures own their own copy of the
//!   receiver and outlive it.
module Conf;
// trace: Each MakeLen closure returns len("r{i}") + i: sum 690 + 19900 = 20590. Each MakeStr closure returns "r{i}" +
// "" whose Length is len("r{i}"): sum 690. Total 20590 + 690 = 21280.

public record Rec(N: int, S: string)
  public method MakeLen(): () -> int
    return lambda() => this.S.Length + this.N;
  end MakeLen;

  public method MakeStr(): () -> string
    return lambda() => this.S + "";
  end MakeStr;
end Rec;

public class Program
  public static method TakeLen(e: Rec): () -> int
    return e.MakeLen();
  end TakeLen;

  public static method TakeStr(e: Rec): () -> string
    return e.MakeStr();
  end TakeStr;

  public static method Main()
    using var fs := new Array<() -> int>();
    using var gs := new Array<() -> string>();
    for var i in 0..<200 do
      var r := new Rec(i, $"r{i}");
      fs.Add(TakeLen(r));
      gs.Add(TakeStr(r));
    end for;
    var total := 0;
    for var f in fs do
      total := total + f();
    end for;
    for var g in gs do
      total := total + g().Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
