//! case: s11_8_9693
//! doc: spec
//! section: 11.8
//! title: an enum listing a derived interface supplies the base interface's static member
//! rule: **T is an enum** that lists I (or any interface extending I) in its inheritance clause and declares the matching public members
//! cites: 11.8, 10.5, 14.2
//! expect: run
//! stdout: 7
//! issue: 9496
//! notes: Harvested from the #9496 review (r43-rev-c229-9794, probe v16_enum_derived_static, admitting
//!   control). E lists IB, which extends IA, and supplies the public static Make that IA declares; 14.2
//!   rule 4 admits it for `where T: IA` (any interface extending I), and T.Make() dispatches to it.
module Conf;

public interface IA
  static method Make(): int;
end IA;

public interface IB: IA
end IB;

public enum E: IB
  A,
  B;

  public static method Make(): int => 7;
end E;

public class Program
  public static method Build<T>(): int where T: IA
    return T.Make();
  end Build;

  public static method Main()
    Console.WriteLine(Build<E>());
  end Main;
end Program;
