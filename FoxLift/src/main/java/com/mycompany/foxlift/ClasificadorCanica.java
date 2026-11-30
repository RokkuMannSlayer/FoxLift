package com.mycompany.foxlift;

import java.io.File;
import java.util.Locale;
import org.neuroph.core.NeuralNetwork;
import org.neuroph.core.data.DataSet;
import org.neuroph.nnet.MultiLayerPerceptron;
import org.neuroph.nnet.learning.MomentumBackpropagation;
import org.neuroph.util.TransferFunctionType;

public class ClasificadorCanica {

    private static final String ARCHIVO_RED = "red_canicas.nnet";

    // Rangos esperados para normalizar entradas a [0, 1]
    private static final double MIN_DIAMETRO = 3.0;
    private static final double MAX_DIAMETRO = 35.0;

    private static final double MIN_PESO = 0.5;
    private static final double MAX_PESO = 25.0;

    private static final double MIN_REDONDEZ = 0.0;
    private static final double MAX_REDONDEZ = 1.0;

    private static final double MIN_DENSIDAD = 0.0;
    private static final double MAX_DENSIDAD = 2.0;

    private static final double UMBRAL_CONFIANZA_MINIMA = 0.50;

    private NeuralNetwork<?> redNeuronal;

    public ClasificadorCanica() {
        inicializarRed();
    }

    // =====================================================
    // INICIALIZAR RED
    // =====================================================

    private void inicializarRed() {
        File archivo = new File(ARCHIVO_RED);

        if (archivo.exists() && archivo.length() > 0) {
            try {
                NeuralNetwork<?> cargada = NeuralNetwork.load(ARCHIVO_RED);
                if (cargada != null && cargada.getInputsCount() == 4 && cargada.getOutputsCount() == 2) {
                    this.redNeuronal = cargada;
                    System.out.println("Red neuronal cargada correctamente desde " + ARCHIVO_RED + ".");
                    return;
                }
            } catch (Exception e) {
                System.out.println("No se pudo cargar la red neuronal (" + e.getMessage() + "). Se entrenará una nueva.");
            }
        }

        entrenarRed();
    }

    // =====================================================
    // ENTRENAR RED
    // =====================================================

    private void entrenarRed() {
        System.out.println("Entrenando red neuronal de clasificación de canicas...");

        DataSet conjuntoEntrenamiento = new DataSet(4, 2);

        // CANICAS: tamaño intermedio (~15-23), peso moderado, alta redondez y densidad
        agregarCanica(conjuntoEntrenamiento, 16.0, 4.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 18.0, 5.2, 0.99, 0.96);
        agregarCanica(conjuntoEntrenamiento, 20.0, 6.1, 0.98, 0.94);
        agregarCanica(conjuntoEntrenamiento, 22.0, 7.0, 0.96, 0.97);
        agregarCanica(conjuntoEntrenamiento, 15.0, 3.8, 0.95, 0.93);
        agregarCanica(conjuntoEntrenamiento, 19.0, 5.8, 0.99, 0.98);
        agregarCanica(conjuntoEntrenamiento, 23.0, 7.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 17.0, 4.2, 0.96, 0.94);
        agregarCanica(conjuntoEntrenamiento, 21.0, 6.8, 0.98, 0.96);

        // NO CANICAS: objetos muy chicos/grandes, baja redondez o combinaciones atípicas
        agregarNoCanica(conjuntoEntrenamiento, 5.0, 1.0, 0.60, 0.30);
        agregarNoCanica(conjuntoEntrenamiento, 30.0, 15.0, 0.70, 0.50);
        agregarNoCanica(conjuntoEntrenamiento, 10.0, 12.0, 0.55, 0.40);
        agregarNoCanica(conjuntoEntrenamiento, 28.0, 3.0, 0.65, 0.30);
        agregarNoCanica(conjuntoEntrenamiento, 8.0, 8.0, 0.50, 0.70);
        agregarNoCanica(conjuntoEntrenamiento, 30.0, 18.0, 0.40, 0.80);
        agregarNoCanica(conjuntoEntrenamiento, 12.0, 2.0, 0.70, 0.20);
        agregarNoCanica(conjuntoEntrenamiento, 27.0, 10.0, 0.75, 0.60);
        agregarNoCanica(conjuntoEntrenamiento, 7.0, 4.0, 0.45, 0.25);

        MultiLayerPerceptron mlp = new MultiLayerPerceptron(TransferFunctionType.SIGMOID, 4, 8, 2);

        MomentumBackpropagation regla = new MomentumBackpropagation();
        regla.setLearningRate(0.25);
        regla.setMomentum(0.5);
        regla.setMaxIterations(4000);
        regla.setMaxError(0.01);

        mlp.setLearningRule(regla);
        mlp.learn(conjuntoEntrenamiento);

        this.redNeuronal = mlp;
        System.out.printf(
                Locale.US,
                "Entrenamiento finalizado (iteraciones: %d, error total: %.5f).%n",
                regla.getCurrentIteration(),
                regla.getTotalNetworkError()
        );

        try {
            redNeuronal.save(ARCHIVO_RED);
            System.out.println("Red neuronal guardada en: " + ARCHIVO_RED);
        } catch (Exception e) {
            System.out.println("Error guardando la red: " + e.getMessage());
        }
    }

    // =====================================================
    // NORMALIZACIÓN Y CARGA DE MUESTRAS
    // =====================================================

    private double[] normalizarEntradas(double diametro, double peso, double redondez, double densidad) {
        return new double[]{
            normalizar(diametro, MIN_DIAMETRO, MAX_DIAMETRO),
            normalizar(peso, MIN_PESO, MAX_PESO),
            normalizar(redondez, MIN_REDONDEZ, MAX_REDONDEZ),
            normalizar(densidad, MIN_DENSIDAD, MAX_DENSIDAD)
        };
    }

    private double[] normalizarEntradas(CaracteristicasObjeto objeto) {
        return normalizarEntradas(
                objeto.getDiametro(),
                objeto.getPeso(),
                objeto.getRedondez(),
                objeto.getDensidad()
        );
    }

    private double normalizar(double valor, double min, double max) {
        if (!Double.isFinite(valor) || max <= min) {
            return 0.0;
        }
        double norm = (valor - min) / (max - min);
        if (norm < 0.0) return 0.0;
        if (norm > 1.0) return 1.0;
        return norm;
    }

    private void agregarCanica(DataSet conjunto, double diametro, double peso, double redondez, double densidad) {
        conjunto.add(normalizarEntradas(diametro, peso, redondez, densidad), new double[]{1.0, 0.0});
    }

    private void agregarNoCanica(DataSet conjunto, double diametro, double peso, double redondez, double densidad) {
        conjunto.add(normalizarEntradas(diametro, peso, redondez, densidad), new double[]{0.0, 1.0});
    }

    // =====================================================
    // CLASIFICAR Y OBTENER SALIDA
    // =====================================================

    public synchronized String clasificar(CaracteristicasObjeto objeto) {
        double[] salida = obtenerSalida(objeto);
        if (salida[0] > salida[1] && salida[0] >= UMBRAL_CONFIANZA_MINIMA) {
            return "CANICA";
        }
        return "NO CANICA";
    }

    public synchronized double[] obtenerSalida(CaracteristicasObjeto objeto) {
        if (redNeuronal == null || objeto == null) {
            return new double[]{0.0, 1.0};
        }

        double[] entrada = normalizarEntradas(objeto);
        for (double v : entrada) {
            if (!Double.isFinite(v)) {
                return new double[]{0.0, 1.0};
            }
        }

        redNeuronal.setInput(entrada);
        redNeuronal.calculate();
        double[] rawOutput = redNeuronal.getOutput();
        if (rawOutput == null || rawOutput.length < 2) {
            return new double[]{0.0, 1.0};
        }
        return new double[]{rawOutput[0], rawOutput[1]};
    }
}