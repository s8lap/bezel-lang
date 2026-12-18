//! case: s5_1_8805
//! doc: spec
//! section: 5.1
//! title: a float argument at ISerializer.WriteDecimal is rejected: float does not convert to
//!   decimal
//! rule: Between `decimal` and binary floats (`float`, `double`).
//! cites: 5.1, stdlib 2.14
//! expect: reject
//! diagnostic: WriteDecimal
//! notes: Harvested from rev-m42 (#10769): the rejection twin on the binder path.
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    var f: float := 1.5f;
    using var s: ISerializer := new JsonSerializer();
    s.WriteDecimal(f);
    Console.WriteLine(s.ToString());
    return 0;
  end Main;
end Program;
