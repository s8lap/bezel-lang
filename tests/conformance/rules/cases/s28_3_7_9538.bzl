//! case: s28_3_7_9538
//! doc: spec
//! section: 28.3.7
//! title: TryPeek reads the top element and a following TryPop moves the element out
//! rule: `TryPeek` leaves where `TryPop`/`TryDequeue` remove
//! cites: 28.3.7, 22.6, 22.3
//! expect: run
//! stdout: 6
//! issue: 9734
//! notes: Harvested from the #9734 review (probe l5_peek_then_pop; base-green). TryPeek leaves the element and only reads it (3); TryPop removes it and the
//!   move transfers it (3 more): 6.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    using var s := new OwningStack<Pt>();
    s.Push(new Pt(3));
    var pk: Pt? := null;
    if s.TryPeek(out pk) then
      sum += pk!.v;
    end;
    if s.TryPop(out var b) then
      using var y := move b;
      sum += y!.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
