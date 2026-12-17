//! case: s2_8_2_0018
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class instantiated at char reads its indexer
//!   as the char it was constructed with
//! rule: **Instantiate** every public generic type and generic method at
//!   arbitrary module-external type arguments satisfying the declared
//!   constraints. ... An external instantiation behaves identically to a
//!   same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: True
//! notes: Harvested from r47-m15-xmod-generic-refusal (idx_char_element),
//!   the twin of the first #10603 cut that refused char. The corpus
//!   compares the char instead of printing it. Multi-module.
module XAf;
import LXf;

public class AppCf
  public static method Main(): int
    using var b := new GCf<char>('a');
    var r := b[1];
    Console.WriteLine(r = 'a');
    return 0;
  end Main;
end AppCf;
