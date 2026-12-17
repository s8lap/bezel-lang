module XL4;

public record Pt(X: int, Y: int);

public class M4
  public static method MakePt(): Object
    return new Pt(1, 2);
  end MakePt;
end M4;
