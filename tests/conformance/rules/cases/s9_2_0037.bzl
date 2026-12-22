//! case: s9_2_0037
//! doc: spec
//! section: 9.2
//! title: a body record with no stored member is constructed at zero arguments
//! rule: vacuously so when it has none
//! cites: 9.2
//! expect: run
//! stdout: 3
//! issue: 10300
module Conf;

public record Marker
  public method Id(): int => 3;
end Marker;

public class Program
  public static method Main()
    Console.WriteLine(new Marker().Id());
  end Main;
end Program;
