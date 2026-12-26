//! case: s13_7_7810
//! doc: spec
//! section: 13.7
//! title: a public nested type of an internal class is not visible to users of a public interface
//! rule: That of a member is the more restrictive of its declared visibility and the effective
//!   visibility of the type that declares it, as §11.6 says for a nested type.
//! cites: 13.7, 11.6
//! expect: reject
//! diagnostic: 13.7
//! issue: 11382
module Conf;

class Host
  public class Item
  end Item;
end Host;

public interface IShelf
  method Take(i: Host.Item): int;
end IShelf;
