//! case: s28_3_8_9306
//! doc: spec
//! section: 28.3.8
//! title: a lambda borrow-assigning one local does not restrict an owned store into a different local
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.3, 7.4
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a11b_case_arm_lambda_then_owned_store_other). The lambda writes a borrow of the case binding p into
//!   b; the owned store and the move go to the other local c, which no lambda writes. The state match
//!   applies per binding, so c stays an owned local: the move is legal and y reads 5 each iteration:
//!   1000.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Holder
  public owned cur: Pt?;
  public constructor() this.cur := null; end constructor;
end Holder;

public class Program
  public static method Main(): int
    var sum := 0;
    var i := 0;
    while i < 200 do
      using var o := new Pt(3);
      var b: Pt? := null;
      var ob: Object := o;
      case ob of
        var p: Pt => do
          var c: Pt? := null;
          var f := lambda() => do b := p; end;
          c := new Pt(5);
          f();
          using var y := move c;
          sum += y!.v;
        end,
        _ => sum += 0
      end case;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
