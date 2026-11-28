//! case: s28_3_6_9723
//! doc: spec
//! section: 28.3.6
//! title: an interface-implementing instance method returning a fresh query over its field is admitted
//! rule: every return path of a non-`async`, non-iterator method or lambda with such a return type must
//!   supply a fresh or owned frame (an `async` or iterator body does so by construction)
//! cites: 28.3.6, 28.3.5, 11.8
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe a06, trimmed to the
//!   interface-conformance half). The implementation Items() returns a fresh Where over its own owned
//!   field and is called directly and through the interface; [1, 2, 3] with x > 1 leaves 2 either
//!   way.
module Conf;

public interface ISrc
  method Items(): IEnumerable<int>;
end ISrc;

public class Src: ISrc
  private owned _a: Array<int> := [1, 2, 3];

  public method Items(): IEnumerable<int> => _a.Where(lambda(x) => x > 1);
end Src;

public class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      using var s := new Src();
      if s.Items().Count() <> 2 then bad += 1; end if;
      var asI: ISrc := s;
      if asI.Items().Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
