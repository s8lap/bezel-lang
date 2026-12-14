//! case: l2_15_9801
//! doc: stdlib
//! section: 2.15
//! title: the built-in JSON format reached through an ISerializer-typed receiver writes true for WriteBool
//! rule: stdlib §2.15 (v0.361), JSON mapping table: "| `WriteBool` | `true`/`false`. |"
//! cites: 2.15, 2.14, 11.2
//! expect: run
//! output: true
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe bctl_builtin). The built-in-format
//!   control: the §2.14 agent interfaces are implemented by the concrete formats, and a call through an
//!   ISerializer-typed receiver reaches the format's own member.
module Conf;
import System.Serialization;
// trace: stdlib §2.15 declares `public class JsonSerializer: ISerializer` — "Both are ordinary classes implementing
// `ISerializer`/`IDeserializer`; they introduce no language feature" — and the JSON mapping table gives the token
// stream's spelling: "| `WriteBool` | `true`/`false`. |". The receiver here is typed ISerializer, so the call
// `s.WriteBool(true)` is written against the interface and reaches the RECEIVER's own member — the JsonSerializer's
// WriteBool — which writes the JSON token `true` into the document. `js.ToString()` is the format's own accessor
// ("public override method ToString(): string; // convenience: UTF-8 → string"), so the document's text is
// `true`. MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `true`. The mutant — the
// same program with a USER class as the receiver, whose WriteBool prints `user-bool` — was measured to print
// `user-bool` / `Conf.User`, so the case discriminates on the printed stdout: the call reaches the receiver's own
// member, and that member's output is the JSON token the mapping table prescribes.
public class Program
  public static method Write(s: ISerializer)
    s.WriteBool(true);
  end Write;
  public static method Main(): int
    using var js := new JsonSerializer();
    Write(js);
    Console.WriteLine(js.ToString());
    return 0;
  end Main;
end Program;
