//! case: s9_3_6401
//! doc: spec
//! section: 9.3
//! title: a skipped positional field is still rendered by the generated ToString
//! rule: A positional field may carry `equality skip` (§9.2; grammar A.3
//!   `PositionalField`): the field is excluded from equality but present,
//!   constructed, and rendered, and — as everywhere — a skipped field's
//!   inadmissible type does not disqualify the record.
//! cites: 9.3, 9.2, 8.5
//! expect: run
//! stdout: Pos(Lo: 1, N: 4)
//! notes: Harvested from the rvm-11380 review's corpus candidate "a skipped
//!   positional field is still rendered", program b04, whose case id
//!   s9_3_0010 is already taken in the corpus and is re-ided here. §9.3 says a
//!   positional field marked equality skip is excluded from equality but
//!   present, constructed, and rendered, so the generated ToString renders both
//!   fields, in declaration order.
module M;

public record Pos(Lo: int, N: int equality skip);

public class Program
  public static method Main()
    var p := new Pos(1, 4);
    Console.WriteLine($"{p}");
  end Main;
end Program;
