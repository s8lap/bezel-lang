//! case: s22_5_9937
//! doc: spec
//! section: 22.5
//! title: an extension on an interface with a defaulted parameter is found through the interface and
//!   the class
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 26.5, 14.2
//! expect: run
//! output: 8
//!   12
//!   8
//! notes: Harvested from the #9519 review (r43-rev-m216-9519-ff, probe a07). The extension block is on
//!   the interface IShape and Scaled defaults f to 2. Through an IShape-typed value s.Scaled() uses the
//!   default (4 * 2 = 8) and s.Scaled(3) overrides it (12); the class-typed q.Scaled() reaches the same
//!   extension and gives 8.
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Sq: IShape
  public method Area(): int => 4;
end Sq;

extension IShape
  public method Scaled(f: int := 2): int => this.Area() * f;
end;

public class Program
  public static method Main()
    var s: IShape := new Sq();
    Console.WriteLine(s.Scaled());
    Console.WriteLine(s.Scaled(3));
    var q := new Sq();
    Console.WriteLine(q.Scaled());
  end Main;
end Program;
