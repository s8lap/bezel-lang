//! case: s28_9_9403
//! doc: spec
//! section: 28.9
//! title: a record holding one string parameter in two fields stays readable after the closure is released
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 27.5
//! expect: run
//! output: 8
//! notes: Harvested from the #9853 review (r43-rev-c282-9853, probe n06). A string captured by a
//!   closure and stored into a record the closure returns must stay readable after the closure
//!   value is gone: the string is runtime-managed, so no user disposal frees it early. The last
//!   pass builds "p199", length 4. The corpus runner has no sanitizer leg, so this row passes on
//!   the base unless the use-after-free corrupts the output; it is a spec-decided regression
//!   control, not a fail-without row. Green on staging (fix #9853).
module Conf;
public record R2(a: string, b: string);
public class Program
  public static method Mkf(): (string) -> R2 => lambda(s) => new R2(s, s);
  public static method Main()
    var i := 0;
    var k: R2 := new R2("", "");
    while i < 200 do var f := Mkf(); k := f("p" + i.ToString()); i := i + 1; end;
    Console.WriteLine(k.a.Length + k.b.Length);
  end Main;
end Program;
