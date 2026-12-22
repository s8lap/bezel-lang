//! case: s9_8_0058
//! doc: spec
//! section: 9.8
//! title: an inline array field is a serialized component without owned
//! rule: An inline array `[N]T` is a value: it needs no `owned` marker
//! cites: 9.8, 28.5
//! expect: accept
//! issue: 8510
module Conf;

public class Grid: ISerializable, IDeserializable
  public Cells: [3]int;

  public constructor(cells: [3]int)
    Cells := cells;
  end constructor;
end Grid;
