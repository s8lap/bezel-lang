//! case: l2_15_9715
//! doc: stdlib
//! section: 2.15
//! title: the string constructors of JsonDeserializer stay accepted, with and without options
//! rule: public constructor(input: string, options: JsonOptions);
//! cites: 2.15
//! expect: accept
//! notes: Harvested from the #9804 review (r43-rev-c235-9804, probe p3). The string forms are declared in
//!   stdlib 2.15 and must not be swept up by the bare-array refusal.
module Conf;

import System.Serialization;

public class Program
  public static method Open(): int
    using var a := new JsonDeserializer("[1]");
    using var b := new JsonDeserializer("[1]", new JsonOptions(false, 2, false, false, 64));
    return 0;
  end Open;
end Program;
