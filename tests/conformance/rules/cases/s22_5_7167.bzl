//! case: s22_5_7167
//! doc: spec
//! section: 22.5
//! title: a stdlib task factory called without its required parameter is refused
//! rule: public static method Delay(milliseconds: int, token: CancellationToken := CancellationToken.None): Task;
//!   ... Every parameter that declares no default must be bound, positionally or by name;
//!   leaving one unbound is the opposite disposition from binding one twice — it
//!   makes the candidate inapplicable (§22.6), so at an overloaded name an applicable
//!   sibling still resolves and the error is reported only where no candidate survives
//! cites: 22.5, 6.7
//! expect: reject
//! diagnostic: required parameter `milliseconds` is not supplied
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (i005_delay_no_arguments). The stdlib declares
//!   `public static method Delay(milliseconds: int, token: CancellationToken
//!   := CancellationToken.None): Task;` (stdlib §6.7): the `milliseconds`
//!   parameter declares no default, so a call that supplies no argument
//!   leaves it unbound and no candidate survives. The corpus's own search
//!   for this rule ("Every parameter that declares no default must be
//!   bound") found the rows at BinaryDeserializer, Semaphore and
//!   Array<int>.LastIndexOf; this row is the same rule at a stdlib factory.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    using var t := Task.Delay();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
