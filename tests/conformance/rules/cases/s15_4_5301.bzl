//! case: s15_4_5301
//! doc: spec
//! section: 15.4
//! title: a return literal of a [4]int? method reads back each element as written
//! rule: `return [1, 2, 3]` is admitted when the enclosing method's return type
//!   determines the target type
//! cites: 15.1
//! expect: run
//! output: N,7,N,9,
//!   5,6,7,8,
//! issue: 10215
//! notes: R1 returns [null, 7, null, 9] and R2 returns [5, 6, 7, 8]; Show prints
//!   `N,` for a null element and `<value>,` otherwise. Red on an older base
//!   (garbage payloads), green on r30-c1.
module M;
public class Program
  public static method R1(): [4]int?
    return [null, 7, null, 9];
  end R1;
  public static method R2(): [4]int?
    return [5, 6, 7, 8];
  end R2;
  public static method Show(v: [4]int?)
    var i := 0;
    var s := "";
    while i < 4 do
      var e := v[i];
      if e <> null then s := s + $"{e ?? 0},"; else s := s + "N,"; end;
      i := i + 1;
    end;
    Console.WriteLine(s);
  end Show;
  public static method Main(): int
    Show(R1());
    Show(R2());
    return 0;
  end Main;
end Program;
