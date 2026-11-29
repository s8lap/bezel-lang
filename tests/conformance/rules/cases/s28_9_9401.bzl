//! case: s28_9_9401
//! doc: spec
//! section: 28.9
//! title: a record built by a two-return closure from its string parameter outlives the closure
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 27.5
//! expect: run
//! output: 4
//! notes: Harvested from the #9853 review (r43-rev-c282-9853, probe n02). A string captured by a
//!   closure and stored into a record the closure returns must stay readable after the closure
//!   value is gone: the string is runtime-managed, so no user disposal frees it early. The last
//!   pass builds "p199", length 4. The corpus runner has no sanitizer leg, so this row passes on
//!   the base unless the use-after-free corrupts the output; it is a spec-decided regression
//!   control, not a fail-without row. Green on staging (fix #9853).
module Conf;
public record RS(s: string, k: int);
public class Sink
  public property KeepR: RS := new RS("", 0);
end Sink;
public class Program
  public static readonly K: Sink := new Sink();
  public static method Mkf(): (string) -> RS => lambda(s) => do if s.Length > 3 then return new RS(s, 1); end; return new RS(s, 2); end;
  public static method Main()
    var i := 0;
    while i < 200 do var f := Mkf(); K.KeepR := f("p" + i.ToString()); i := i + 1; end;
    Console.WriteLine(K.KeepR.s.Length);
  end Main;
end Program;
