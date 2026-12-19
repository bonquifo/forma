#include "Elements.h"
#include <QHash>

namespace forma {
namespace {
// z, symbol, name, mass, covalent, vdw, vdwEstimated, cpk, commonA
const ElementInfo kTable[kMaxZ + 1] = {
    {0, "X", "Dummy", 0.0, 0.70, 1.50, true, 0xFF1493, 0},
    {1, "H", "Hydrogen", 1.008, 0.31, 1.20, false, 0xFFFFFF, 1},
    {2, "He", "Helium", 4.0026, 0.28, 1.40, false, 0xD9FFFF, 4},
    {3, "Li", "Lithium", 6.94, 1.28, 1.82, false, 0xCC80FF, 7},
    {4, "Be", "Beryllium", 9.0122, 0.96, 1.53, false, 0xC2FF00, 9},
    {5, "B", "Boron", 10.81, 0.84, 1.92, false, 0xFFB5B5, 11},
    {6, "C", "Carbon", 12.011, 0.76, 1.70, false, 0x909090, 12},
    {7, "N", "Nitrogen", 14.007, 0.71, 1.55, false, 0x3050F8, 14},
    {8, "O", "Oxygen", 15.999, 0.66, 1.52, false, 0xFF0D0D, 16},
    {9, "F", "Fluorine", 18.998, 0.57, 1.47, false, 0x90E050, 19},
    {10, "Ne", "Neon", 20.180, 0.58, 1.54, false, 0xB3E3F5, 20},
    {11, "Na", "Sodium", 22.990, 1.66, 2.27, false, 0xAB5CF2, 23},
    {12, "Mg", "Magnesium", 24.305, 1.41, 1.73, false, 0x8AFF00, 24},
    {13, "Al", "Aluminium", 26.982, 1.21, 1.84, false, 0xBFA6A6, 27},
    {14, "Si", "Silicon", 28.085, 1.11, 2.10, false, 0xF0C8A0, 28},
    {15, "P", "Phosphorus", 30.974, 1.07, 1.80, false, 0xFF8000, 31},
    {16, "S", "Sulfur", 32.06, 1.05, 1.80, false, 0xFFFF30, 32},
    {17, "Cl", "Chlorine", 35.45, 1.02, 1.75, false, 0x1FF01F, 35},
    {18, "Ar", "Argon", 39.95, 1.06, 1.88, false, 0x80D1E3, 40},
    {19, "K", "Potassium", 39.098, 2.03, 2.75, false, 0x8F40D4, 39},
    {20, "Ca", "Calcium", 40.078, 1.76, 2.31, false, 0x3DFF00, 40},
    {21, "Sc", "Scandium", 44.956, 1.70, 2.11, true, 0xE6E6E6, 45},
    {22, "Ti", "Titanium", 47.867, 1.60, 2.00, true, 0xBFC2C7, 48},
    {23, "V", "Vanadium", 50.942, 1.53, 2.00, true, 0xA6A6AB, 51},
    {24, "Cr", "Chromium", 51.996, 1.39, 2.00, true, 0x8A99C7, 52},
    {25, "Mn", "Manganese", 54.938, 1.39, 2.00, true, 0x9C7AC7, 55},
    {26, "Fe", "Iron", 55.845, 1.32, 2.00, true, 0xE06633, 56},
    {27, "Co", "Cobalt", 58.933, 1.26, 2.00, true, 0xF090A0, 59},
    {28, "Ni", "Nickel", 58.693, 1.24, 1.63, false, 0x50D050, 58},
    {29, "Cu", "Copper", 63.546, 1.32, 1.40, false, 0xC88033, 63},
    {30, "Zn", "Zinc", 65.38, 1.22, 1.39, false, 0x7D80B0, 64},
    {31, "Ga", "Gallium", 69.723, 1.22, 1.87, false, 0xC28F8F, 69},
    {32, "Ge", "Germanium", 72.630, 1.20, 2.11, false, 0x668F8F, 74},
    {33, "As", "Arsenic", 74.922, 1.19, 1.85, false, 0xBD80E3, 75},
    {34, "Se", "Selenium", 78.971, 1.20, 1.90, false, 0xFFA100, 80},
    {35, "Br", "Bromine", 79.904, 1.20, 1.85, false, 0xA62929, 79},
    {36, "Kr", "Krypton", 83.798, 1.16, 2.02, false, 0x5CB8D1, 84},
    {37, "Rb", "Rubidium", 85.468, 2.20, 3.03, false, 0x702EB0, 85},
    {38, "Sr", "Strontium", 87.62, 1.95, 2.49, false, 0x00FF00, 88},
    {39, "Y", "Yttrium", 88.906, 1.90, 2.00, true, 0x94FFFF, 89},
    {40, "Zr", "Zirconium", 91.224, 1.75, 2.00, true, 0x94E0E0, 90},
    {41, "Nb", "Niobium", 92.906, 1.64, 2.00, true, 0x73C2C9, 93},
    {42, "Mo", "Molybdenum", 95.95, 1.54, 2.00, true, 0x54B5B5, 98},
    {43, "Tc", "Technetium", 98.0, 1.47, 2.00, true, 0x3B9E9E, 98},
    {44, "Ru", "Ruthenium", 101.07, 1.46, 2.00, true, 0x248F8F, 102},
    {45, "Rh", "Rhodium", 102.91, 1.42, 2.00, true, 0x0A7D8C, 103},
    {46, "Pd", "Palladium", 106.42, 1.39, 1.63, false, 0x006985, 106},
    {47, "Ag", "Silver", 107.87, 1.45, 1.72, false, 0xC0C0C0, 107},
    {48, "Cd", "Cadmium", 112.41, 1.44, 1.58, false, 0xFFD98F, 114},
    {49, "In", "Indium", 114.82, 1.42, 1.93, false, 0xA67573, 115},
    {50, "Sn", "Tin", 118.71, 1.39, 2.17, false, 0x668080, 120},
    {51, "Sb", "Antimony", 121.76, 1.39, 2.06, false, 0x9E63B5, 121},
    {52, "Te", "Tellurium", 127.60, 1.38, 2.06, false, 0xD47A00, 130},
    {53, "I", "Iodine", 126.90, 1.39, 1.98, false, 0x940094, 127},
    {54, "Xe", "Xenon", 131.29, 1.40, 2.16, false, 0x429EB0, 132},
    {55, "Cs", "Caesium", 132.91, 2.44, 3.43, false, 0x57178F, 133},
    {56, "Ba", "Barium", 137.33, 2.15, 2.68, false, 0x00C900, 138},
    {57, "La", "Lanthanum", 138.91, 2.07, 2.00, true, 0x70D4FF, 139},
    {58, "Ce", "Cerium", 140.12, 2.04, 2.00, true, 0xFFFFC7, 140},
    {59, "Pr", "Praseodymium", 140.91, 2.03, 2.00, true, 0xD9FFC7, 141},
    {60, "Nd", "Neodymium", 144.24, 2.01, 2.00, true, 0xC7FFC7, 142},
    {61, "Pm", "Promethium", 145.0, 1.99, 2.00, true, 0xA3FFC7, 145},
    {62, "Sm", "Samarium", 150.36, 1.98, 2.00, true, 0x8FFFC7, 152},
    {63, "Eu", "Europium", 151.96, 1.98, 2.00, true, 0x61FFC7, 153},
    {64, "Gd", "Gadolinium", 157.25, 1.96, 2.00, true, 0x45FFC7, 158},
    {65, "Tb", "Terbium", 158.93, 1.94, 2.00, true, 0x30FFC7, 159},
    {66, "Dy", "Dysprosium", 162.50, 1.92, 2.00, true, 0x1FFFC7, 164},
    {67, "Ho", "Holmium", 164.93, 1.92, 2.00, true, 0x00FF9C, 165},
    {68, "Er", "Erbium", 167.26, 1.89, 2.00, true, 0x00E675, 166},
    {69, "Tm", "Thulium", 168.93, 1.90, 2.00, true, 0x00D452, 169},
    {70, "Yb", "Ytterbium", 173.05, 1.87, 2.00, true, 0x00BF38, 174},
    {71, "Lu", "Lutetium", 174.97, 1.87, 2.00, true, 0x00AB24, 175},
    {72, "Hf", "Hafnium", 178.49, 1.75, 2.00, true, 0x4DC2FF, 180},
    {73, "Ta", "Tantalum", 180.95, 1.70, 2.00, true, 0x4DA6FF, 181},
    {74, "W", "Tungsten", 183.84, 1.62, 2.00, true, 0x2194D6, 184},
    {75, "Re", "Rhenium", 186.21, 1.51, 2.00, true, 0x267DAB, 187},
    {76, "Os", "Osmium", 190.23, 1.44, 2.00, true, 0x266696, 192},
    {77, "Ir", "Iridium", 192.22, 1.41, 2.00, true, 0x175487, 193},
    {78, "Pt", "Platinum", 195.08, 1.36, 1.75, false, 0xD0D0E0, 195},
    {79, "Au", "Gold", 196.97, 1.36, 1.66, false, 0xFFD123, 197},
    {80, "Hg", "Mercury", 200.59, 1.32, 1.55, false, 0xB8B8D0, 202},
    {81, "Tl", "Thallium", 204.38, 1.45, 1.96, false, 0xA6544D, 205},
    {82, "Pb", "Lead", 207.2, 1.46, 2.02, false, 0x575961, 208},
    {83, "Bi", "Bismuth", 208.98, 1.48, 2.07, false, 0x9E4FB5, 209},
    {84, "Po", "Polonium", 209.0, 1.40, 1.97, false, 0xAB5C00, 209},
    {85, "At", "Astatine", 210.0, 1.50, 2.02, false, 0x754F45, 210},
    {86, "Rn", "Radon", 222.0, 1.50, 2.20, false, 0x428296, 222},
    {87, "Fr", "Francium", 223.0, 2.60, 3.48, false, 0x420066, 223},
    {88, "Ra", "Radium", 226.0, 2.21, 2.83, false, 0x007D00, 226},
    {89, "Ac", "Actinium", 227.0, 2.15, 2.00, true, 0x70ABFA, 227},
    {90, "Th", "Thorium", 232.04, 2.06, 2.00, true, 0x00BAFF, 232},
    {91, "Pa", "Protactinium", 231.04, 2.00, 2.00, true, 0x00A1FF, 231},
    {92, "U", "Uranium", 238.03, 1.96, 1.86, false, 0x008FFF, 238},
    {93, "Np", "Neptunium", 237.0, 1.90, 2.00, true, 0x0080FF, 237},
    {94, "Pu", "Plutonium", 244.0, 1.87, 2.00, true, 0x006BFF, 244},
    {95, "Am", "Americium", 243.0, 1.80, 2.00, true, 0x545CF2, 243},
    {96, "Cm", "Curium", 247.0, 1.69, 2.00, true, 0x785CE3, 247},
    {97, "Bk", "Berkelium", 247.0, 1.60, 2.00, true, 0x8A4FE3, 247},
    {98, "Cf", "Californium", 251.0, 1.60, 2.00, true, 0xA136D4, 251},
    {99, "Es", "Einsteinium", 252.0, 1.60, 2.00, true, 0xB31FD4, 252},
    {100, "Fm", "Fermium", 257.0, 1.60, 2.00, true, 0xB31FBA, 257},
    {101, "Md", "Mendelevium", 258.0, 1.60, 2.00, true, 0xB30DA6, 258},
    {102, "No", "Nobelium", 259.0, 1.60, 2.00, true, 0xBD0D87, 259},
    {103, "Lr", "Lawrencium", 266.0, 1.60, 2.00, true, 0xC70066, 266},
    {104, "Rf", "Rutherfordium", 267.0, 1.60, 2.00, true, 0xCC0059, 267},
    {105, "Db", "Dubnium", 268.0, 1.60, 2.00, true, 0xD1004F, 268},
    {106, "Sg", "Seaborgium", 269.0, 1.60, 2.00, true, 0xD90045, 269},
    {107, "Bh", "Bohrium", 270.0, 1.60, 2.00, true, 0xE00038, 270},
    {108, "Hs", "Hassium", 269.0, 1.60, 2.00, true, 0xE6002E, 269},
    {109, "Mt", "Meitnerium", 278.0, 1.60, 2.00, true, 0xEB0026, 278},
    {110, "Ds", "Darmstadtium", 281.0, 1.60, 2.00, true, 0xEB0026, 281},
    {111, "Rg", "Roentgenium", 282.0, 1.60, 2.00, true, 0xEB0026, 282},
    {112, "Cn", "Copernicium", 285.0, 1.60, 2.00, true, 0xEB0026, 285},
    {113, "Nh", "Nihonium", 286.0, 1.60, 2.00, true, 0xEB0026, 286},
    {114, "Fl", "Flerovium", 289.0, 1.60, 2.00, true, 0xEB0026, 289},
    {115, "Mc", "Moscovium", 290.0, 1.60, 2.00, true, 0xEB0026, 290},
    {116, "Lv", "Livermorium", 293.0, 1.60, 2.00, true, 0xEB0026, 293},
    {117, "Ts", "Tennessine", 294.0, 1.60, 2.00, true, 0xEB0026, 294},
    {118, "Og", "Oganesson", 294.0, 1.60, 2.00, true, 0xEB0026, 294},
};
} // namespace

const ElementInfo& element(int z) {
    if (z < 1 || z > kMaxZ) return kTable[0];
    return kTable[z];
}

int elementFromSymbol(const QString& symbol) {
    static const QHash<QString, int> map = [] {
        QHash<QString, int> m;
        for (int z = 1; z <= kMaxZ; ++z) m.insert(QString::fromLatin1(kTable[z].symbol).toLower(), z);
        m.insert(QStringLiteral("d"), 1); // deuterium symbol maps to hydrogen (isotope set by caller)
        m.insert(QStringLiteral("t"), 1);
        return m;
    }();
    return map.value(symbol.trimmed().toLower(), 0);
}

QString elementSymbol(int z) { return QString::fromLatin1(element(z).symbol); }
QString elementName(int z) { return QString::fromLatin1(element(z).name); }

uint32_t studioColor(int z) {
    switch (z) {
    case 1: return 0xEAE6DC;  // ivory hydrogen
    case 6: return 0x3B3E44;  // satin graphite carbon
    case 7: return 0x2F5BE0;  // blue nitrogen
    case 8: return 0xD3262A;  // red oxygen
    case 14: return 0xC4C8CE; // satin silver silicon
    case 11: return 0x9C7BE0; // sodium (lilac)
    case 17: return 0x48C268; // chlorine (green)
    case 16: return 0xE2C547;
    case 15: return 0xE58A2E;
    case 9: return 0x8FD068;
    default: return element(z).cpk;
    }
}

} // namespace forma
