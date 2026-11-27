// A slender column, 10 x 10 mm square and 200 mm tall, standing on the
// origin: 20000 mm3; I = 10^4 / 12 = 833.33 mm4 about either axis.
SetFactory("OpenCASCADE");
Box(1) = {0, 0, 0, 10, 10, 200};
