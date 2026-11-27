//! case: s28_9_9952
//! doc: spec
//! section: 28.9
//! title: a closure returning a captured function value, called and discarded 200x, leaves the capture
//!   usable
//! rule: Runtime management governs the *function value itself*
//! cites: 28.9, 27.5, 27.6
//! expect: run
//! stdout: 2210
//! notes: Harvested from the #9525 review (r43-rev-m222-9525, probe p06). The closure mm builds
//!   closures that return the captured function value h. f is h, so f(1) is 11 on each of 200
//!   iterations; a discarded call mm()() releases only its unnamed closure objects, not h, which must
//!   still be callable afterwards: h(0) is 10, so the total is 2200 + 10 = 2210.
module Conf;

public class Program
  public static method Main()
    var t := 0;
    var h := lambda(x: int) => x + 10;
    var mm := lambda(): () -> (int) -> int => lambda(): (int) -> int => h;
    for var i in 0 ..< 200 do
      var f := mm()();
      t := t + f(1);
      _ := mm()();
    end for;
    Console.WriteLine(t + h(0));
  end Main;
end Program;
