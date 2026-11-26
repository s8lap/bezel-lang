//! case: s8_3_9924
//! doc: spec
//! section: 8.3
//! title: an enum method that calls this.Equals compares the underlying integers
//! rule: Underlying integer equality
//! cites: 8.3, 10.4
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe f_iface_enum). Red is 0 and Green is 1:
//!   True, False.
module Conf;

public enum Color
  Red, Green;

  public method Is(o: Color): bool => this.Equals(o);
end Color;

public class Program
  public static method Main(): int
    Console.WriteLine(Color.Red.Is(Color.Red));
    Console.WriteLine(Color.Red.Is(Color.Green));
    return 0;
  end Main;
end Program;
