//! case: s11_8_9692
//! doc: spec
//! section: 11.8
//! title: an enum with a public static witness satisfies a static-member interface constraint
//! rule: **T is an enum** that lists I (or any interface extending I) in its inheritance clause and declares the matching public members
//! cites: 11.8, 10.5, 14.2
//! expect: run
//! stdout: 7
//! issue: 9496
//! notes: Harvested from the #9496 review (r43-rev-c229-9794, probe v7_enum_static_supplied, admitting twin of
//!   s11_8_9690 and s11_8_9691). E supplies public static Make, so it satisfies `where T: IMake` (14.2
//!   rule 4) and Build<E> dispatches T.Make() to it (11.8).
module Conf;

public interface IMake
  static method Make(): int;
end IMake;

public enum E: IMake
  A,
  B;

  public static method Make(): int => 7;
end E;

public class Program
  public static method Build<T>(): int where T: IMake
    return T.Make();
  end Build;

  public static method Main()
    Console.WriteLine(Build<E>());
  end Main;
end Program;
